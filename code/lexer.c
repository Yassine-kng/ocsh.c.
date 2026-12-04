/* ============================================================================
 * lexer.c  —  Analyse lexicale : découper une ligne en TOKENS
 * ----------------------------------------------------------------------------
 * Responsable : Membre A
 *
 * Le lexer lit la ligne caractère par caractère et fabrique une liste de
 * tokens (mots ou opérateurs). Exemple :
 *
 *   show f.txt -> wc -l > "mon resultat.txt" &
 *   [MOT show] [MOT f.txt] [PIPE] [MOT wc] [MOT -l] [REDIR_OUT]
 *   [MOT mon resultat.txt] [ARRIERE_PLAN]
 *
 * Il gère :
 *   - les espaces et tabulations (séparateurs de mots) ;
 *   - les guillemets simples '...'  : texte pris TEL QUEL (pas d'expansion) ;
 *   - les guillemets doubles "..."  : un seul mot, mais $ est développé ;
 *   - l'antislash \  : le caractère suivant perd son sens spécial ;
 *   - les opérateurs  ->  >  >>  <  &  (hors guillemets seulement) ;
 *   - les commentaires : # en début de mot ignore la fin de la ligne.
 *
 * Il fonctionne comme une petite "machine à états" : selon qu'on est hors
 * guillemets, dans '...' ou dans "...", un même caractère n'a pas le même
 * sens (par exemple '>' est un opérateur dehors, mais du texte dedans).
 * ========================================================================== */

#include "ocsh.h"

/* ============================================================================
 * PARTIE 1 : un "tampon" de texte qui grandit tout seul
 * ----------------------------------------------------------------------------
 * Pendant la lecture d'un mot, on ne connaît pas sa longueur finale.
 * Le tampon ajoute les caractères un par un et agrandit sa mémoire quand
 * c'est nécessaire (realloc).
 * "static" = ces fonctions ne servent qu'à l'intérieur de lexer.c.
 * ========================================================================== */

typedef struct {
    char   *donnees;    /* le texte en cours de construction                */
    size_t  longueur;   /* nombre de caractères déjà écrits                 */
    size_t  capacite;   /* taille de la mémoire réservée                    */
} Tampon;

/* Ajoute UN caractère à la fin du tampon.                                  */
static void tampon_ajouter_car(Tampon *t, char c)
{
    /* +2 : la place du nouveau caractère ET du '\0' final.                 */
    if (t->longueur + 2 > t->capacite) {
        t->capacite = (t->capacite == 0) ? 32 : t->capacite * 2;
        t->donnees  = xrealloc(t->donnees, t->capacite);   /* utils.c       */
    }
    t->donnees[t->longueur] = c;
    t->longueur++;
    t->donnees[t->longueur] = '\0';   /* le texte reste toujours terminé    */
}

/* Ajoute un texte entier à la fin du tampon.                               */
static void tampon_ajouter_texte(Tampon *t, const char *s)
{
    while (*s != '\0') {
        tampon_ajouter_car(t, *s);
        s++;
    }
}

/* Rend le texte construit (à libérer plus tard avec free) et remet le
 * tampon à zéro pour le mot suivant.                                       */
static char *tampon_extraire(Tampon *t)
{
    char *resultat;

    if (t->donnees == NULL)            /* mot vide, par exemple ""          */
        resultat = xstrdup("");
    else
        resultat = t->donnees;         /* on "donne" la mémoire au token    */

    t->donnees  = NULL;
    t->longueur = 0;
    t->capacite = 0;
    return resultat;
}

/* ============================================================================
 * PARTIE 2 : la liste de tokens
 * ========================================================================== */

/* Ajoute un token à la fin de la liste (texte = NULL pour un opérateur).   */
static void ajouter_token(ListeTokens *liste, TypeToken type, char *texte)
{
    if (liste->nb == liste->capacite) {
        liste->capacite = (liste->capacite == 0) ? 8 : liste->capacite * 2;
        liste->tokens   = xrealloc(liste->tokens,
                                   liste->capacite * sizeof(Token));
    }
    liste->tokens[liste->nb].type  = type;
    liste->tokens[liste->nb].texte = texte;
    liste->nb++;
}

/* Si un mot est en cours de construction, on le termine et on l'ajoute.    */
static void terminer_mot(ListeTokens *liste, Tampon *mot, int *mot_en_cours)
{
    if (*mot_en_cours) {
        ajouter_token(liste, TOK_MOT, tampon_extraire(mot));
        *mot_en_cours = 0;
    }
}

/* Appelle l'expansion (Membre D) pour un '$' ou un '`', ajoute le résultat
 * au mot, et renvoie le nombre de caractères de la ligne consommés.        */
static int developper(const char *p, Tampon *mot)
{
    char *resultat = NULL;
    int   consommes = developper_special(p, &resultat);

    if (resultat != NULL) {
        tampon_ajouter_texte(mot, resultat);
        free(resultat);
    }
    return (consommes > 0) ? consommes : 1;   /* toujours avancer d'au moins 1 */
}

/* Le mot en cours commence-t-il par "NOM=" ? (affectation : A=$(cmd), export B=...)
 * Dans ce cas, comme bash, le résultat d'une expansion n'est PAS découpé.   */
static int ressemble_affectation(const Tampon *mot)
{
    size_t i = 0;
    if (mot->donnees == NULL)
        return 0;
    if (!(mot->donnees[0] == '_' || (mot->donnees[0] >= 'a' && mot->donnees[0] <= 'z')
          || (mot->donnees[0] >= 'A' && mot->donnees[0] <= 'Z')))
        return 0;
    while (mot->donnees[i] == '_' || (mot->donnees[i] >= 'a' && mot->donnees[i] <= 'z')
           || (mot->donnees[i] >= 'A' && mot->donnees[i] <= 'Z')
           || (mot->donnees[i] >= '0' && mot->donnees[i] <= '9'))
        i++;
    return mot->donnees[i] == '=';
}

/* Expansion HORS guillemets : le résultat est découpé en mots sur les espaces,
 * tabulations et retours à la ligne (comme bash) :  list $(say a b)  donne
 * DEUX arguments. Entre guillemets ("$(...)"), le résultat reste un seul mot.
 * Une expansion vide hors guillemets ne crée pas de mot.                   */
static int developper_et_decouper(const char *p, ListeTokens *liste,
                                  Tampon *mot, int *mot_en_cours)
{
    char *resultat = NULL;
    int   consommes = developper_special(p, &resultat);
    int   decouper = !ressemble_affectation(mot);

    if (resultat != NULL) {
        for (const char *r = resultat; *r != '\0'; r++) {
            if (decouper && (*r == ' ' || *r == '\t' || *r == '\n')) {
                terminer_mot(liste, mot, mot_en_cours);
            } else {
                tampon_ajouter_car(mot, *r);
                *mot_en_cours = 1;
            }
        }
        free(resultat);
    }
    return (consommes > 0) ? consommes : 1;
}

/* ============================================================================
 * PARTIE 3 : le lexer lui-même (la machine à états)
 * ========================================================================== */

/* Les trois "états" possibles pendant la lecture.                          */
typedef enum {
    HORS_GUILLEMETS,      /* état normal                                    */
    DANS_SIMPLES,         /* entre '...'                                    */
    DANS_DOUBLES          /* entre "..."                                    */
} Etat;

int lexer(const char *ligne, ListeTokens *liste)
{
    Tampon mot = { NULL, 0, 0 };   /* le mot en cours de construction        */
    int    mot_en_cours = 0;       /* 1 si on a commencé un mot              */
    Etat   etat = HORS_GUILLEMETS;
    size_t i = 0;                  /* position dans la ligne                 */

    /* Liste vide au départ. */
    liste->tokens   = NULL;
    liste->nb       = 0;
    liste->capacite = 0;

    while (ligne[i] != '\0') {
        char c       = ligne[i];       /* caractère actuel                   */
        char suivant = ligne[i + 1];   /* caractère d'après ('\0' si fin)    */

        /* ======================= ÉTAT : DANS '...' ======================= */
        if (etat == DANS_SIMPLES) {
            if (c == '\'')
                etat = HORS_GUILLEMETS;      /* fin des guillemets simples   */
            else
                tampon_ajouter_car(&mot, c); /* TOUT est du texte, même $   */
            i++;
            continue;
        }

        /* ======================= ÉTAT : DANS "..." ======================= */
        if (etat == DANS_DOUBLES) {
            if (c == '"') {
                etat = HORS_GUILLEMETS;      /* fin des guillemets doubles   */
                i++;
            } else if (c == '\\' && suivant != '\0'
                       && strchr("$\"\\`", suivant) != NULL) {
                /* Dans "...", \ ne protège que $ " \ et `                   */
                tampon_ajouter_car(&mot, suivant);
                i += 2;
            } else if (c == '$' || c == '`') {
                i += developper(&ligne[i], &mot);   /* expansion autorisée   */
            } else {
                tampon_ajouter_car(&mot, c);  /* espaces, >, -> : du texte  */
                i++;
            }
            continue;
        }

        /* ===================== ÉTAT : HORS GUILLEMETS ===================== */

        /* 1. Espace ou tabulation : fin du mot en cours.                    */
        if (c == ' ' || c == '\t') {
            terminer_mot(liste, &mot, &mot_en_cours);
            i++;
            continue;
        }

        /* 2. Commentaire : '#' au DÉBUT d'un mot -> on ignore la suite.
         *    (Dans "abc#def", le # fait partie du mot.)                     */
        if (c == '#' && !mot_en_cours)
            break;

        /* 3. Ouverture de guillemets : le mot commence (même s'il est vide,
         *    car "" doit donner un mot vide).                               */
        if (c == '\'') {
            etat = DANS_SIMPLES;
            mot_en_cours = 1;
            i++;
            continue;
        }
        if (c == '"') {
            etat = DANS_DOUBLES;
            mot_en_cours = 1;
            i++;
            continue;
        }

        /* 4. Antislash : le caractère suivant est pris tel quel.
         *    Exemple : \> donne le texte ">" et non une redirection.         */
        if (c == '\\') {
            if (suivant != '\0') {
                tampon_ajouter_car(&mot, suivant);
                mot_en_cours = 1;
                i += 2;
            } else {
                i++;                     /* \ tout seul en fin de ligne     */
            }
            continue;
        }

        /* 5. $ ou ` : expansion (Membre D). Une variable vide hors
         *    guillemets ne crée pas de mot (comme bash).                    */
        if (c == '$' || c == '`') {
            i += developper_et_decouper(&ligne[i], liste, &mot, &mot_en_cours);
            continue;
        }

        /* 6. Les opérateurs. Chacun termine d'abord le mot en cours.        */
        if (c == '-' && suivant == '>') {          /*  ->  (deux caractères) */
            terminer_mot(liste, &mot, &mot_en_cours);
            ajouter_token(liste, TOK_PIPE, NULL);
            i += 2;
            continue;
        }
        if (c == '>') {
            terminer_mot(liste, &mot, &mot_en_cours);
            if (suivant == '>') {                  /*  >>                    */
                ajouter_token(liste, TOK_REDIR_APPEND, NULL);
                i += 2;
            } else {                               /*  >                     */
                ajouter_token(liste, TOK_REDIR_OUT, NULL);
                i++;
            }
            continue;
        }
        if (c == '<') {                            /*  <                     */
            terminer_mot(liste, &mot, &mot_en_cours);
            ajouter_token(liste, TOK_REDIR_IN, NULL);
            i++;
            continue;
        }
        if (c == '&') {                            /*  &                     */
            terminer_mot(liste, &mot, &mot_en_cours);
            ajouter_token(liste, TOK_ARRIERE_PLAN, NULL);
            i++;
            continue;
        }

        /* 7. Tout le reste est un caractère normal du mot.
         *    ('-' suivi d'autre chose que '>' aussi : "wc -l" marche.)      */
        tampon_ajouter_car(&mot, c);
        mot_en_cours = 1;
        i++;
    }

    /* Fin de ligne : si un guillemet est resté ouvert, c'est une erreur.   */
    if (etat != HORS_GUILLEMETS) {
        fprintf(stderr, "ocsh: erreur de syntaxe : guillemet %s non fermé\n",
                (etat == DANS_SIMPLES) ? "'" : "\"");
        free(mot.donnees);
        liberer_tokens(liste);
        return -1;
    }

    /* Le dernier mot de la ligne n'est suivi d'aucun espace : on le termine. */
    terminer_mot(liste, &mot, &mot_en_cours);
    return 0;
}

/* ============================================================================
 * PARTIE 4 : libérer et afficher
 * ========================================================================== */

/* Rend toute la mémoire de la liste : chaque texte, puis le tableau.       */
void liberer_tokens(ListeTokens *liste)
{
    for (int i = 0; i < liste->nb; i++)
        free(liste->tokens[i].texte);     /* free(NULL) ne fait rien : OK   */
    free(liste->tokens);
    liste->tokens   = NULL;
    liste->nb       = 0;
    liste->capacite = 0;
}

/* Renvoie le texte d'un opérateur, pour les messages d'erreur du parser.   */
const char *nom_operateur(TypeToken type)
{
    switch (type) {
        case TOK_PIPE:         return "->";
        case TOK_REDIR_IN:     return "<";
        case TOK_REDIR_OUT:    return ">";
        case TOK_REDIR_APPEND: return ">>";
        case TOK_ARRIERE_PLAN: return "&";
        default:               return "mot";
    }
}

/* Affiche les tokens, par exemple :
 *   [MOT "say"] [MOT "hello world"] [REDIR_OUT >] [MOT "f.txt"]
 * Activé avec la variable d'environnement OCSH_DEBUG (voir executor.c).   */
void afficher_tokens(const ListeTokens *liste)
{
    for (int i = 0; i < liste->nb; i++) {
        const Token *t = &liste->tokens[i];
        switch (t->type) {
            case TOK_MOT:          printf("[MOT \"%s\"] ", t->texte); break;
            case TOK_PIPE:         printf("[PIPE ->] ");               break;
            case TOK_REDIR_IN:     printf("[REDIR_IN <] ");            break;
            case TOK_REDIR_OUT:    printf("[REDIR_OUT >] ");           break;
            case TOK_REDIR_APPEND: printf("[REDIR_APPEND >>] ");       break;
            case TOK_ARRIERE_PLAN: printf("[ARRIERE_PLAN &] ");        break;
        }
    }
    printf("\n");
    fflush(stdout);   /* afficher tout de suite, AVANT que la commande tourne */
}
