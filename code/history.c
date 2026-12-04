/* ============================================================================
 * history.c  —  Historique (past), lecture du clavier (readline), complétion
 * ----------------------------------------------------------------------------
 * Responsable : Membre B          Jalon 5 : "historique et complétion"
 *
 * 1. HISTORIQUE : une liste de lignes gardée DANS LA MÉMOIRE d'ocsh (c'est
 *    pour ça que "past" est un builtin). Comme la mémoire d'un processus
 *    disparaît à sa mort, on la sauvegarde dans ~/.ocsh_history à la sortie
 *    et on la relit au démarrage.
 *
 * 2. READLINE : le terminal est normalement en "mode canonique" : le pilote
 *    du terminal (dans le noyau) garde la ligne jusqu'à Entrée, donc le
 *    programme ne voit ni Tab ni les flèches. La bibliothèque GNU readline
 *    passe le terminal en mode non canonique et gère chaque touche :
 *    flèches haut/bas (historique), gauche/droite, Tab (complétion).
 *
 *    Le Makefile ajoute -DOCSH_READLINE et -lreadline. Avec
 *    "make READLINE=0", ocsh se replie sur getline (sans flèches ni Tab).
 * ========================================================================== */

#include "ocsh.h"

#ifdef OCSH_READLINE
#include <readline/readline.h>
#include <readline/history.h>
#endif

/* Lecture simple d'une ligne (sans prompt) : utilisée quand l'entrée n'est
 * PAS un terminal, par exemple  echo "path" | ./ocsh  ou  ./ocsh < fichier.
 * Évite que readline affiche le prompt et recopie la commande.             */
static char *lire_sans_terminal(void)
{
    char   *ligne  = NULL;
    size_t  taille = 0;
    ssize_t lus    = getline(&ligne, &taille, stdin);
    if (lus == -1) {
        free(ligne);
        return NULL;
    }
    if (lus > 0 && ligne[lus - 1] == '\n')
        ligne[lus - 1] = '\0';
    return ligne;
}

#define HISTORIQUE_MAX 500

static char *g_historique[HISTORIQUE_MAX];
static int   g_nb_historique  = 0;
static int   g_numero_premier = 1;

/* ============================================================================
 * PARTIE 1 : l'historique en mémoire
 * ========================================================================== */

/* Ajoute une ligne (sauf vide ou identique à la précédente).               */
void historique_ajouter(const char *ligne)
{
    const char *p = ligne;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '\0')
        return;

    if (g_nb_historique > 0
        && strcmp(g_historique[g_nb_historique - 1], ligne) == 0)
        return;

    if (g_nb_historique == HISTORIQUE_MAX) {      /* plein : oublier la plus */
        free(g_historique[0]);                    /* ancienne                */
        memmove(&g_historique[0], &g_historique[1],
                (HISTORIQUE_MAX - 1) * sizeof(char *));
        g_nb_historique--;
        g_numero_premier++;
    }
    g_historique[g_nb_historique++] = xstrdup(ligne);

#ifdef OCSH_READLINE
    add_history(ligne);          /* pour que la flèche haut la retrouve      */
#endif
}

/* Le builtin past : liste numérotée.                                       */
void historique_afficher(void)
{
    for (int i = 0; i < g_nb_historique; i++)
        printf("%5d  %s\n", g_numero_premier + i, g_historique[i]);
}

void historique_liberer(void)
{
    for (int i = 0; i < g_nb_historique; i++)
        free(g_historique[i]);
    g_nb_historique = 0;
#ifdef OCSH_READLINE
    clear_history();
#endif
}

/* ============================================================================
 * PARTIE 2 : sauvegarde dans ~/.ocsh_history
 * ========================================================================== */

/* Construit "/home/ali/.ocsh_history" dans "chemin". 0 = ok, -1 sinon.     */
static int chemin_historique(char *chemin, size_t taille)
{
    const char *home = getenv("HOME");
    if (home == NULL)
        return -1;
    snprintf(chemin, taille, "%s/.ocsh_history", home);
    return 0;
}

/* Au démarrage : relire le fichier, une commande par ligne.               */
void historique_charger(void)
{
    char    chemin[4096];
    FILE   *f;
    char   *ligne  = NULL;
    size_t  taille = 0;
    ssize_t lus;

    if (chemin_historique(chemin, sizeof(chemin)) < 0)
        return;
    f = fopen(chemin, "r");            /* "r" = lecture                      */
    if (f == NULL)
        return;                        /* pas encore de fichier : normal    */

    while ((lus = getline(&ligne, &taille, f)) != -1) {
        if (lus > 0 && ligne[lus - 1] == '\n')
            ligne[lus - 1] = '\0';
        historique_ajouter(ligne);
    }
    free(ligne);
    fclose(f);
}

/* À la sortie (quit ou Ctrl+D) : écrire toute la liste dans le fichier.    */
void historique_sauvegarder(void)
{
    char  chemin[4096];
    FILE *f;

    if (chemin_historique(chemin, sizeof(chemin)) < 0)
        return;
    f = fopen(chemin, "w");            /* "w" = écriture (écrase le fichier) */
    if (f == NULL)
        return;
    for (int i = 0; i < g_nb_historique; i++)
        fprintf(f, "%s\n", g_historique[i]);
    fclose(f);
}

/* ============================================================================
 * PARTIE 3 : lire une ligne au clavier
 * ========================================================================== */

#ifdef OCSH_READLINE

/* --- Complétion par Tab ------------------------------------------------------
 * readline appelle generateur_commandes() plusieurs fois : etat == 0 la
 * première fois, puis 1, 2... Elle renvoie à chaque appel UN nom qui
 * commence par "texte" (alloué avec malloc), puis NULL quand c'est fini.  */
static char *generateur_commandes(const char *texte, int etat)
{
    static int    index;               /* "static" : garde sa valeur entre */
    static size_t longueur;            /* deux appels                      */
    const char   *nom;

    if (etat == 0) {                   /* premier appel : on recommence    */
        index    = 0;
        longueur = strlen(texte);
    }
    while ((nom = nom_commande_numero(index)) != NULL) {
        index++;
        if (strncmp(nom, texte, longueur) == 0)
            return xstrdup(nom);
    }
    return NULL;
}

/* Premier mot de la ligne (start == 0) : compléter avec NOS commandes
 * (go, say, list, newdir...). Les autres mots : noms de fichiers, la
 * complétion par défaut de readline (on renvoie NULL).                     */
static char **completion_ocsh(const char *texte, int debut, int fin)
{
    (void)fin;
    if (debut == 0)
        return rl_completion_matches(texte, generateur_commandes);
    return NULL;
}

void readline_initialiser(void)
{
    rl_readline_name = "ocsh";
    rl_attempted_completion_function = completion_ocsh;
    rl_catch_signals = 0;              /* ocsh gère lui-même SIGINT         */
}

/* readline affiche le prompt, gère les touches, et renvoie la ligne
 * (allouée avec malloc, sans le '\n'), ou NULL sur Ctrl+D.                 */
char *lire_ligne_clavier(const char *prompt)
{
    if (!isatty(STDIN_FILENO))
        return lire_sans_terminal();
    return readline(prompt);
}

#else  /* ---------------- version sans readline (make READLINE=0) -------- */

void readline_initialiser(void)
{
}

char *lire_ligne_clavier(const char *prompt)
{
    if (isatty(STDIN_FILENO)) {        /* prompt seulement sur un terminal */
        printf("%s", prompt);
        fflush(stdout);
    }
    return lire_sans_terminal();       /* NULL = Ctrl+D                    */
}

#endif
