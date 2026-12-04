/* ============================================================================
 * repl.c  —  La boucle REPL d'ocsh (Read - Eval - Print - Loop)
 * ----------------------------------------------------------------------------
 * Responsable : Membre A          Jalon 1 du sujet
 *
 * Le shell répète sans fin :
 *   0. annoncer les tâches en arrière-plan terminées
 *   1. afficher le prompt "ocsh> " et LIRE une ligne au clavier
 *   2. la mémoriser dans l'historique
 *   3. l'EXÉCUTER (en la confiant à executer_ligne)
 *   4. recommencer
 * Il s'arrête quand l'utilisateur tape Ctrl+D (fin de fichier) ou "quit".
 *
 * La lecture passe par lire_ligne_clavier() (history.c) : avec readline,
 * on a les flèches, l'historique et la complétion par Tab ; sans readline
 * (make READLINE=0), c'est un simple getline.
 * ========================================================================== */

#include "ocsh.h"

/* ----------------------------------------------------------------------------
 * Un bloc if / while / for tapé AU CLAVIER : on lit les lignes suivantes
 * avec le prompt "> " (comme bash) jusqu'à ce que le bloc soit fermé
 * (compteur de profondeur revenu à 0), puis on exécute toutes les lignes
 * avec executer_lignes() : la MÊME fonction que le mode script.
 * -------------------------------------------------------------------------- */
static void lire_et_executer_bloc(char *premiere)
{
    char **lignes     = NULL;
    int    nb         = 0;
    int    profondeur = profondeur_ligne(premiere);

    lignes = xrealloc(lignes, sizeof(char *));
    lignes[nb++] = xstrdup(premiere);

    while (profondeur > 0) {
        g_au_prompt = 1;
        char *suite = lire_ligne_clavier("> ");
        g_au_prompt = 0;

        if (suite == NULL) {               /* Ctrl+D avant la fin du bloc   */
            fprintf(stderr, "\nocsh: erreur de syntaxe : "
                            "fin de saisie inattendue (fi ou done manquant)\n");
            g_dernier_statut = 2;
            break;
        }
        historique_ajouter(suite);
        profondeur += profondeur_ligne(suite);
        lignes = xrealloc(lignes, (nb + 1) * sizeof(char *));
        lignes[nb++] = suite;              /* suite a déjà été allouée       */
    }

    if (profondeur <= 0)                   /* bloc complet (ou "fi" égaré :
                                            * script.c affiche l'erreur)     */
        executer_lignes(lignes, nb);

    for (int i = 0; i < nb; i++)
        free(lignes[i]);
    free(lignes);
}

int boucle_repl(void)
{
    char *ligne;

    while (!g_doit_quitter) {

        /* ---- 0. Annoncer les tâches en & terminées (jobs.c)
         *         ex. "[1]+  Done    sleep 10"                             */
        jobs_afficher_termines();

        /* ---- 1. Afficher le prompt et lire une ligne -------------------
         * g_au_prompt = 1 : si Ctrl+C arrive pendant la lecture, le
         * gestionnaire (signals.c) réaffiche un prompt propre.
         * La ligne est allouée avec malloc, sans le '\n' final.
         * NULL veut dire Ctrl+D (EOF = End Of File) : on quitte.          */
        g_au_prompt = 1;
        ligne = lire_ligne_clavier(OCSH_PROMPT);
        g_au_prompt = 0;

        if (ligne == NULL) {
            printf("\n");          /* pour que le prompt de bash soit propre */
            break;
        }

        /* ---- 2. Mémoriser la ligne (past, flèche haut) ----------------- */
        historique_ajouter(ligne);

        /* ---- 3. L'exécuter -----------------------------------------------
         *   if / while / for (ou fi, done... égarés) : bloc multi-lignes
         *   sinon : lexer -> parser -> exécution                          */
        if (commence_par_mot_cle(ligne))
            lire_et_executer_bloc(ligne);
        else
            executer_ligne(ligne);

        free(ligne);               /* chaque ligne a sa propre mémoire       */

        /* ---- 4. On recommence (retour en haut du while) ---------------- */
    }

    return g_dernier_statut;       /* ocsh se termine avec le dernier $?    */
}
