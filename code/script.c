/* ============================================================================
 * script.c  —  Mode script et structures de contrôle  if / while / for
 * ----------------------------------------------------------------------------
 * Responsable : Membre A          Jalon 6 du sujet
 *
 * Utilisé pour :
 *   - le mode script :   ./ocsh demo.ocsh
 *   - le fichier ~/.ocshrc au démarrage (variables.c)
 *   - les blocs if / while / for tapés au clavier (repl.c)
 *
 * SYNTAXE (chaque mot-clé sur sa propre ligne) :
 *
 *   if COMMANDE            while COMMANDE          for VAR in mot1 mot2 ...
 *   then                   do                      do
 *       commandes              commandes               commandes ($VAR)
 *   else                   done                    done
 *       commandes
 *   fi
 *
 * LE PRINCIPE CLÉ (leçon 10) : la condition est une COMMANDE. On l'exécute
 * et on regarde son code de retour : 0 = VRAI (succès), autre = FAUX.
 * C'est l'inverse du C ! Pour comparer, on utilise le programme externe
 * "test" :  if test -f f.txt     while test $I -le 3
 *
 * MÉTHODE :
 *   1. Tout le fichier est chargé en mémoire (tableau de lignes), puis le
 *      fichier est FERMÉ. (Sa position de lecture serait partagée avec les
 *      enfants après fork : un enfant pourrait la déplacer.)
 *   2. executer_bloc() parcourt les lignes. Une ligne normale part dans
 *      executer_ligne() (lexer -> parser -> exécution). Une ligne qui
 *      commence par if / while / for ouvre un BLOC : on cherche sa fin
 *      (fi / done) avec un COMPTEUR DE PROFONDEUR, puis on l'exécute.
 *   3. Le corps d'un bloc est lui-même exécuté par executer_bloc() : c'est
 *      une fonction RÉCURSIVE, ce qui gère les blocs imbriqués.
 *   4. Les lignes restent du TEXTE BRUT : l'expansion ($I...) est refaite
 *      à chaque exécution, sinon "while test $I -le 3" ne finirait jamais.
 * ========================================================================== */

#include "ocsh.h"

/* ============================================================================
 * PARTIE 1 : reconnaître les mots-clés
 * ========================================================================== */

typedef enum {
    MC_AUCUN,                     /* ligne normale (commande)               */
    MC_IF, MC_THEN, MC_ELSE, MC_FI,
    MC_WHILE, MC_FOR, MC_DO, MC_DONE
} MotCle;

/* Regarde le PREMIER mot de la ligne. Si c'est un mot-clé, le renvoie, et
 * fait pointer *reste juste après ce mot (espaces sautés).
 *   "  while test $I -le 3"  ->  MC_WHILE, reste = "test $I -le 3"        */
static MotCle mot_cle(const char *ligne, const char **reste)
{
    static const struct { const char *mot; MotCle mc; } TABLE[] = {
        { "if", MC_IF },     { "then", MC_THEN }, { "else", MC_ELSE },
        { "fi", MC_FI },     { "while", MC_WHILE }, { "for", MC_FOR },
        { "do", MC_DO },     { "done", MC_DONE },   { NULL, MC_AUCUN }
    };
    const char *debut = ligne;
    size_t      longueur = 0;

    while (*debut == ' ' || *debut == '\t')            /* sauter les espaces */
        debut++;
    while (debut[longueur] != '\0' && debut[longueur] != ' '
           && debut[longueur] != '\t')
        longueur++;

    for (int i = 0; TABLE[i].mot != NULL; i++) {
        if (strlen(TABLE[i].mot) == longueur
            && strncmp(debut, TABLE[i].mot, longueur) == 0) {
            if (reste != NULL) {
                const char *r = debut + longueur;
                while (*r == ' ' || *r == '\t')
                    r++;
                *reste = r;
            }
            return TABLE[i].mc;
        }
    }
    return MC_AUCUN;
}

/* Effet d'une ligne sur la profondeur des blocs :
 *   if / while / for  -> +1 (on ouvre un bloc)
 *   fi / done         -> -1 (on en ferme un)
 *   autre             ->  0                                               */
int profondeur_ligne(const char *ligne)
{
    switch (mot_cle(ligne, NULL)) {
        case MC_IF: case MC_WHILE: case MC_FOR: return +1;
        case MC_FI: case MC_DONE:               return -1;
        default:                                return 0;
    }
}

/* 1 si la ligne commence par un mot-clé (utilisé par repl.c).             */
int commence_par_mot_cle(const char *ligne)
{
    return mot_cle(ligne, NULL) != MC_AUCUN;
}

/* Le texte "reste" est-il vide (ou seulement un commentaire) ?             */
static int reste_vide(const char *reste)
{
    while (*reste == ' ' || *reste == '\t')
        reste++;
    return *reste == '\0' || *reste == '#';
}

/* ============================================================================
 * PARTIE 2 : outils pour trouver la structure des blocs
 * ========================================================================== */

/* Mis à 1 dès qu'une erreur de syntaxe est trouvée : le script s'arrête
 * (comme bash, qui n'exécute pas un script mal formé jusqu'au bout).      */
static int g_erreur_syntaxe = 0;

static void erreur_script(int index_ligne, const char *message)
{
    fprintf(stderr, "ocsh: ligne %d : erreur de syntaxe : %s\n",
            index_ligne + 1, message);
    g_erreur_syntaxe  = 1;
    g_dernier_statut  = 2;
}

/* Trouve la ligne qui FERME le bloc ouvert juste avant "debut".
 * Compteur de profondeur : il part de 1 (le bloc ouvert), +1 à chaque
 * if/while/for, -1 à chaque fi/done. La fin est là où il revient à 0.
 *
 *   for N in 1 2        profondeur 1
 *   do
 *       if test ...     profondeur 2
 *       fi              profondeur 1   <- pas encore la fin
 *   done                profondeur 0   <- FIN DU BLOC
 *
 * Renvoie l'index de cette ligne, ou -1 si elle n'existe pas.             */
static int trouver_fin_bloc(char **lignes, int debut, int fin)
{
    int profondeur = 1;
    for (int i = debut; i < fin; i++) {
        profondeur += profondeur_ligne(lignes[i]);
        if (profondeur == 0)
            return i;
    }
    return -1;
}

/* Prochaine ligne utile (ni vide, ni commentaire) entre i et fin, ou -1.  */
static int ligne_utile_suivante(char **lignes, int i, int fin)
{
    for (; i < fin; i++)
        if (!reste_vide(lignes[i]))
            return i;
    return -1;
}

/* Vérifie que la ligne "index" est exactement le mot-clé "attendu", seul
 * sur sa ligne. Sinon, affiche l'erreur et renvoie -1.                    */
static int verifier_mot_cle(char **lignes, int index, MotCle attendu,
                            const char *message)
{
    const char *reste;
    if (index < 0 || mot_cle(lignes[index], &reste) != attendu) {
        erreur_script(index < 0 ? 0 : index, message);
        return -1;
    }
    if (!reste_vide(reste)) {
        erreur_script(index, "un mot-clé doit être seul sur sa ligne "
                             "(then, else, do, fi, done)");
        return -1;
    }
    return 0;
}

/* Exécute une condition (texte brut) et renvoie 1 si elle est VRAIE.
 * executer_ligne fait l'expansion, puis lance la commande : son $? décide. */
static int condition_vraie(const char *condition)
{
    char *copie = xstrdup(condition);
    executer_ligne(copie);
    free(copie);
    return g_dernier_statut == 0;          /* 0 = succès = VRAI            */
}

/* ============================================================================
 * PARTIE 3 : exécuter les lignes et les blocs
 * ----------------------------------------------------------------------------
 * Chaque fonction executer_if/while/for reçoit l'index de sa ligne
 * d'ouverture et renvoie l'index de la ligne À EXÉCUTER ENSUITE (juste
 * après fi/done), ou -1 en cas d'erreur.
 * ========================================================================== */

static void executer_bloc(char **lignes, int debut, int fin);

/* ---- if CONDITION / then / ... / [else / ...] / fi ---------------------- */
static int executer_if(char **lignes, int i, int fin, const char *condition)
{
    int fin_if, ligne_then, ligne_else = -1, profondeur = 0;

    if (reste_vide(condition)) {
        erreur_script(i, "'if' sans condition");
        return -1;
    }
    fin_if = trouver_fin_bloc(lignes, i + 1, fin);
    if (fin_if < 0) {
        erreur_script(i, "'if' sans 'fi'");
        return -1;
    }
    ligne_then = ligne_utile_suivante(lignes, i + 1, fin_if);
    if (verifier_mot_cle(lignes, ligne_then, MC_THEN,
                         "'then' attendu après 'if'") < 0)
        return -1;
    if (verifier_mot_cle(lignes, fin_if, MC_FI, "'fi' attendu") < 0)
        return -1;

    /* Chercher un "else" qui appartient à CE if (profondeur 0), et pas à
     * un if imbriqué.                                                      */
    for (int k = ligne_then + 1; k < fin_if; k++) {
        if (profondeur == 0 && mot_cle(lignes[k], NULL) == MC_ELSE) {
            if (ligne_else >= 0) {
                erreur_script(k, "deux 'else' pour le même 'if'");
                return -1;
            }
            if (verifier_mot_cle(lignes, k, MC_ELSE, "") < 0)
                return -1;
            ligne_else = k;
        }
        profondeur += profondeur_ligne(lignes[k]);
    }

    /* 1. Exécuter la condition, 2. choisir la branche.                     */
    if (condition_vraie(condition)) {
        executer_bloc(lignes, ligne_then + 1,
                      (ligne_else >= 0) ? ligne_else : fin_if);
    } else if (ligne_else >= 0) {
        executer_bloc(lignes, ligne_else + 1, fin_if);
    } else {
        g_dernier_statut = 0;     /* aucune branche exécutée : $? = 0 (bash) */
    }
    return fin_if + 1;
}

/* ---- while CONDITION / do / ... / done ---------------------------------- */
static int executer_while(char **lignes, int i, int fin, const char *condition)
{
    int fin_while, ligne_do, code = 0;

    if (reste_vide(condition)) {
        erreur_script(i, "'while' sans condition");
        return -1;
    }
    fin_while = trouver_fin_bloc(lignes, i + 1, fin);
    if (fin_while < 0) {
        erreur_script(i, "'while' sans 'done'");
        return -1;
    }
    ligne_do = ligne_utile_suivante(lignes, i + 1, fin_while);
    if (verifier_mot_cle(lignes, ligne_do, MC_DO,
                         "'do' attendu après 'while'") < 0
        || verifier_mot_cle(lignes, fin_while, MC_DONE, "'done' attendu") < 0)
        return -1;

    /* La condition est RÉEXÉCUTÉE avant chaque tour (texte brut : $I est
     * redéveloppé à chaque fois).                                          */
    while (!g_doit_quitter && !g_erreur_syntaxe && condition_vraie(condition)) {
        executer_bloc(lignes, ligne_do + 1, fin_while);
        code = g_dernier_statut;
    }
    if (!g_erreur_syntaxe)
        g_dernier_statut = code;  /* $? = dernière commande du corps, ou 0 */
    return fin_while + 1;
}

/* ---- for VAR in mot1 mot2 ... / do / ... / done ------------------------- */
static int executer_for(char **lignes, int i, int fin, const char *texte)
{
    char        variable[256];
    const char *p = texte;
    size_t      n = 0;
    int         fin_for, ligne_do, code = 0;

    /* 1. Le nom de la variable : "N" dans "for N in 1 2 3".               */
    while (p[n] != '\0' && p[n] != ' ' && p[n] != '\t' && n < sizeof(variable) - 1)
        n++;
    memcpy(variable, p, n);
    variable[n] = '\0';
    if (!nom_variable_valide(variable)) {
        erreur_script(i, "nom de variable invalide après 'for'");
        return -1;
    }

    /* 2. Le mot "in", puis la liste.                                      */
    p += n;
    while (*p == ' ' || *p == '\t')
        p++;
    if (strncmp(p, "in", 2) != 0 || (p[2] != ' ' && p[2] != '\t' && p[2] != '\0')) {
        erreur_script(i, "'in' attendu après 'for VARIABLE'");
        return -1;
    }
    const char *liste = p + 2;

    /* 3. La structure du bloc.                                            */
    fin_for = trouver_fin_bloc(lignes, i + 1, fin);
    if (fin_for < 0) {
        erreur_script(i, "'for' sans 'done'");
        return -1;
    }
    ligne_do = ligne_utile_suivante(lignes, i + 1, fin_for);
    if (verifier_mot_cle(lignes, ligne_do, MC_DO,
                         "'do' attendu après 'for'") < 0
        || verifier_mot_cle(lignes, fin_for, MC_DONE, "'done' attendu") < 0)
        return -1;

    /* 4. Développer la liste UNE fois (le lexer fait l'expansion de
     *    $VAR et $(...)), puis la ranger mot par mot.
     *    Ainsi  for F in $(list)  donne un tour par fichier.  */
    ListeTokens tokens;
    char      **mots = NULL;
    int         nb_mots = 0;

    if (lexer(liste, &tokens) < 0) {
        erreur_script(i, "liste du 'for' invalide");
        return -1;
    }
    for (int t = 0; t < tokens.nb; t++) {
        if (tokens.tokens[t].type != TOK_MOT) {
            liberer_tokens(&tokens);
            for (int k = 0; k < nb_mots; k++)
                free(mots[k]);
            free(mots);
            erreur_script(i, "opérateur interdit dans la liste du 'for'");
            return -1;
        }
        /* Le lexer a déjà découpé les $(...) et $VAR non quotés ; un mot entre
         * guillemets ("a b") reste UN seul mot, comme en bash.                */
        mots = xrealloc(mots, (nb_mots + 1) * sizeof(char *));
        mots[nb_mots++] = xstrdup(tokens.tokens[t].texte);
    }
    liberer_tokens(&tokens);

    /* 5. Un tour par mot : VARIABLE = mot, puis exécuter le corps.        */
    for (int k = 0; k < nb_mots && !g_doit_quitter && !g_erreur_syntaxe; k++) {
        variable_definir(variable, mots[k]);
        executer_bloc(lignes, ligne_do + 1, fin_for);
        code = g_dernier_statut;
    }
    for (int k = 0; k < nb_mots; k++)
        free(mots[k]);
    free(mots);

    if (!g_erreur_syntaxe)
        g_dernier_statut = code;
    return fin_for + 1;
}

/* ----------------------------------------------------------------------------
 * executer_bloc : exécute les lignes [debut, fin[ une par une.
 * RÉCURSIVE : le corps d'un if/while/for est exécuté par cette même
 * fonction, qui peut à son tour rencontrer un if, etc. (poupées russes).
 * -------------------------------------------------------------------------- */
static void executer_bloc(char **lignes, int debut, int fin)
{
    int i = debut;

    while (i >= 0 && i < fin && !g_doit_quitter && !g_erreur_syntaxe) {
        const char *reste;

        switch (mot_cle(lignes[i], &reste)) {
            case MC_AUCUN:                   /* commande normale            */
                executer_ligne(lignes[i]);
                i++;
                break;
            case MC_IF:
                i = executer_if(lignes, i, fin, reste);
                break;
            case MC_WHILE:
                i = executer_while(lignes, i, fin, reste);
                break;
            case MC_FOR:
                i = executer_for(lignes, i, fin, reste);
                break;
            default: {                       /* then, else, do, fi, done    */
                char message[128];           /* sans bloc ouvert            */
                const char *noms[] = { "", "if", "then", "else", "fi",
                                       "while", "for", "do", "done" };
                snprintf(message, sizeof(message), "'%s' inattendu",
                         noms[mot_cle(lignes[i], NULL)]);
                erreur_script(i, message);
                return;
            }
        }
    }
}

/* Point d'entrée : exécute un tableau de lignes. Renvoie le dernier $?.   */
int executer_lignes(char **lignes, int nb)
{
    g_erreur_syntaxe = 0;
    executer_bloc(lignes, 0, nb);
    return g_dernier_statut;
}

/* ============================================================================
 * PARTIE 4 : charger un fichier en mémoire et l'exécuter
 * ========================================================================== */

int executer_fichier(const char *chemin)
{
    FILE    *f;
    char    *ligne  = NULL;
    size_t   taille = 0;
    ssize_t  lus;
    char   **lignes = NULL;
    int      nb = 0, capacite = 0;

    f = fopen(chemin, "r");
    if (f == NULL) {
        fprintf(stderr, "ocsh: %s: %s\n", chemin, strerror(errno));
        return 127;                       /* comme bash : script introuvable */
    }

    while ((lus = getline(&ligne, &taille, f)) != -1) {
        if (lus > 0 && ligne[lus - 1] == '\n')
            ligne[lus - 1] = '\0';
        if (nb == capacite) {
            capacite = (capacite == 0) ? 16 : capacite * 2;
            lignes = xrealloc(lignes, capacite * sizeof(char *));
        }
        lignes[nb++] = xstrdup(ligne);
    }
    free(ligne);
    fclose(f);        /* fermé AVANT toute exécution (voir en-tête)         */

    executer_lignes(lignes, nb);

    for (int i = 0; i < nb; i++)
        free(lignes[i]);
    free(lignes);
    return g_dernier_statut;
}
