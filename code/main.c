/* ============================================================================
 * main.c  —  Point de départ du programme ocsh
 * ----------------------------------------------------------------------------
 * Responsable : Membre A
 *
 * Le système d'exploitation commence toujours l'exécution d'un programme C
 * par la fonction main(). Ici, main() :
 *   1. crée les variables globales partagées ($?, $!, drapeau "quitter") ;
 *   2. choisit le mode : script (fichier) ou interactif (clavier) ;
 *   3. renvoie au système le code de sortie d'ocsh.
 * ========================================================================== */

#include "ocsh.h"

/* Création RÉELLE des variables globales annoncées avec "extern" dans ocsh.h.
 * Elles existent une seule fois, ici, et tous les fichiers peuvent les lire. */
int   g_dernier_statut = 0; /* $? vaut 0 au démarrage (aucune erreur)        */
int   g_doit_quitter   = 0; /* 0 = continuer, 1 = sortir de la boucle         */
pid_t g_dernier_pid_ap = 0; /* $! : aucun processus en arrière-plan encore    */

/* argc : nombre de mots tapés pour lancer ocsh (le nom du programme compris)
 * argv : tableau de ces mots.
 *   ./ocsh             -> argc = 1, argv = {"./ocsh"}
 *   ./ocsh demo.ocsh   -> argc = 2, argv = {"./ocsh", "demo.ocsh"}        */
int main(int argc, char *argv[])
{
    int code;

    if (argc > 1) {
        /* ======================= MODE SCRIPT ==============================
         * Pas de prompt, pas d'historique, pas de .ocshrc (comme bash) :
         * un script doit se comporter pareil chez tout le monde.
         * Le code de sortie d'ocsh = le $? de la dernière commande.        */
        installer_signaux_shell(0);
        jobs_mode_script();       /* pas de prompt : pas de "[1] pid" ni "Done" */
        code = executer_fichier(argv[1]);
        variables_liberer();
        return code;
    }

    /* ======================== MODE INTERACTIF ============================ */
    installer_signaux_shell(1);   /* Ctrl+C ne tue pas ocsh, SIGCHLD, ...   */
    if (!isatty(STDIN_FILENO))    /* echo "cmd" | ./ocsh : pas de [1] ni Done */
        jobs_mode_script();
    readline_initialiser();       /* complétion par Tab (history.c)         */
    historique_charger();         /* relire ~/.ocsh_history                 */
    charger_ocshrc();             /* exécuter ~/.ocshrc s'il existe         */

    code = boucle_repl();         /* la boucle Lire -> Exécuter             */

    historique_sauvegarder();     /* écrire ~/.ocsh_history                 */
    historique_liberer();
    variables_liberer();
    return code;
}
