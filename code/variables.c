/* ============================================================================
 * variables.c  —  Variables du shell, export et fichier .ocshrc
 * ----------------------------------------------------------------------------
 * Responsable : Membre D          Jalons 4 et 5
 *
 * Deux sortes de variables (leçon 8) :
 *
 *   NOM=Ali         variable LOCALE : connue seulement d'ocsh, rangée dans
 *                   la table g_locales ci-dessous. Les programmes lancés
 *                   ne la voient pas.
 *   export NOM=Ali  variable d'ENVIRONNEMENT : rangée avec setenv() dans
 *                   l'environnement du processus ocsh. Au fork, l'enfant en
 *                   reçoit une copie, et execvp la transmet au programme.
 *
 * Pour LIRE $NOM : on cherche d'abord dans les locales, puis avec getenv().
 *
 * POURQUOI les affectations et export sont faits DANS le shell : comme
 * pour go (leçon 4), un enfant ne peut pas modifier son parent. Un export
 * fait dans un enfant disparaîtrait avec lui.
 * ========================================================================== */

#include "ocsh.h"

/* ============================================================================
 * PARTIE 1 : la table des variables locales
 * ========================================================================== */

typedef struct {
    char *nom;
    char *valeur;
} Variable;

static Variable *g_locales     = NULL;   /* tableau dynamique                */
static int       g_nb_locales  = 0;
static int       g_cap_locales = 0;

/* Renvoie la position de "nom" dans la table, ou -1 s'il n'y est pas.      */
static int chercher_locale(const char *nom)
{
    for (int i = 0; i < g_nb_locales; i++)
        if (strcmp(g_locales[i].nom, nom) == 0)
            return i;
    return -1;
}

/* Retire une variable locale (quand elle est exportée, elle passe dans
 * l'environnement : on ne la garde pas en double).                         */
static void supprimer_locale(const char *nom)
{
    int i = chercher_locale(nom);
    if (i < 0)
        return;
    free(g_locales[i].nom);
    free(g_locales[i].valeur);
    g_locales[i] = g_locales[g_nb_locales - 1];   /* la dernière prend sa place */
    g_nb_locales--;
}

/* ============================================================================
 * PARTIE 2 : lire, définir, exporter
 * ========================================================================== */

/* Valeur de la variable "nom" : locale d'abord, puis environnement.
 * Renvoie NULL si elle n'existe pas (l'expansion donnera alors "").        */
const char *variable_lire(const char *nom)
{
    int i = chercher_locale(nom);
    if (i >= 0)
        return g_locales[i].valeur;
    return getenv(nom);
}

/* NOM=valeur : si la variable est déjà dans l'environnement (exportée),
 * on la met à jour là-bas ; sinon c'est une variable locale.               */
void variable_definir(const char *nom, const char *valeur)
{
    if (getenv(nom) != NULL) {
        setenv(nom, valeur, 1);           /* 1 = écraser l'ancienne valeur  */
        return;
    }

    int i = chercher_locale(nom);
    if (i >= 0) {                         /* déjà connue : changer la valeur */
        free(g_locales[i].valeur);
        g_locales[i].valeur = xstrdup(valeur);
        return;
    }

    if (g_nb_locales == g_cap_locales) {  /* nouvelle : agrandir si besoin  */
        g_cap_locales = (g_cap_locales == 0) ? 8 : g_cap_locales * 2;
        g_locales = xrealloc(g_locales, g_cap_locales * sizeof(Variable));
    }
    g_locales[g_nb_locales].nom    = xstrdup(nom);
    g_locales[g_nb_locales].valeur = xstrdup(valeur);
    g_nb_locales++;
}

/* export NOM=valeur  ou  export NOM
 * Place la variable dans l'ENVIRONNEMENT d'ocsh (setenv), pour que tous
 * les programmes lancés ensuite en héritent.                               */
void variable_exporter(const char *nom, const char *valeur)
{
    if (valeur == NULL) {
        /* "export NOM" : prendre la valeur locale si elle existe.          */
        int i = chercher_locale(nom);
        if (i >= 0)
            valeur = g_locales[i].valeur;
        else if (getenv(nom) != NULL)
            return;                       /* déjà exportée : rien à faire   */
        else
            valeur = "";                  /* choix d'ocsh : exportée vide   */
    }
    setenv(nom, valeur, 1);   /* setenv fait sa propre copie : on peut ...  */
    supprimer_locale(nom);    /* ... supprimer la locale juste après        */
}

/* Un nom valide : commence par une lettre ou '_', puis lettres, chiffres
 * ou '_'.   NOM, mon_var, X2 : valides.    2X, a-b : invalides.            */
int nom_variable_valide(const char *nom)
{
    if (nom[0] == '\0')
        return 0;
    if (!(nom[0] == '_' || (nom[0] >= 'a' && nom[0] <= 'z')
                        || (nom[0] >= 'A' && nom[0] <= 'Z')))
        return 0;
    for (int i = 1; nom[i] != '\0'; i++) {
        char c = nom[i];
        if (!(c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                       || (c >= '0' && c <= '9')))
            return 0;
    }
    return 1;
}

/* Le mot ressemble-t-il à "NOM=valeur" avec un NOM valide ?               */
int est_affectation(const char *mot)
{
    const char *egal = strchr(mot, '=');
    if (egal == NULL || egal == mot)      /* pas de '=' ou "=valeur"        */
        return 0;

    char *nom = strndup(mot, egal - mot); /* la partie avant le '='         */
    int   ok  = nom_variable_valide(nom);
    free(nom);
    return ok;
}

/* Exécute une affectation "NOM=valeur" (le mot a déjà été vérifié).       */
void affectation_appliquer(const char *mot)
{
    const char *egal = strchr(mot, '=');
    char *nom = strndup(mot, egal - mot);
    variable_definir(nom, egal + 1);      /* egal + 1 : juste après le '='  */
    free(nom);
}

/* Libère toutes les variables locales (à la sortie d'ocsh).                */
void variables_liberer(void)
{
    for (int i = 0; i < g_nb_locales; i++) {
        free(g_locales[i].nom);
        free(g_locales[i].valeur);
    }
    free(g_locales);
    g_locales = NULL;
    g_nb_locales = g_cap_locales = 0;
}

/* ============================================================================
 * PARTIE 3 : le fichier de configuration ~/.ocshrc
 * ----------------------------------------------------------------------------
 * Exécuté au démarrage en MODE INTERACTIF seulement (comme ~/.bashrc).
 * S'il n'existe pas, on ne dit rien : il est optionnel.
 * Chaque ligne passe par executer_fichier() -> executer_ligne(), la MÊME
 * fonction que pour les lignes tapées au clavier.
 * ========================================================================== */
void charger_ocshrc(void)
{
    const char *home = getenv("HOME");
    char        chemin[4096];

    if (home == NULL)
        return;
    snprintf(chemin, sizeof(chemin), "%s/.ocshrc", home);

    if (access(chemin, R_OK) != 0)   /* access : le fichier est-il lisible ? */
        return;                      /* absent : on l'ignore sans message   */

    executer_fichier(chemin);
}
