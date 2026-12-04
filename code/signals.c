/* ============================================================================
 * signals.c  —  Gestion des signaux SIGINT, SIGQUIT et SIGCHLD
 * ----------------------------------------------------------------------------
 * Responsable : Membre C          Jalon 3 : "signaux SIGINT / SIGCHLD"
 *
 * Ce qu'on veut (leçon 7) :
 *
 *   Signal            ocsh (le shell)          enfant 1er plan   enfant &
 *   SIGINT  (Ctrl+C)  gestionnaire : survit    défaut : meurt    ignoré
 *   SIGQUIT (Ctrl+\)  ignoré                   défaut            ignoré
 *   SIGCHLD           gestionnaire : waitpid   défaut            défaut
 *
 * RÈGLES d'un gestionnaire de signal : il peut interrompre le programme
 * N'IMPORTE OÙ (même au milieu d'un printf ou d'un malloc). Il ne doit
 * donc utiliser que des fonctions "sûres" : write, waitpid, _exit...
 * Pas de printf, pas de malloc. Et il doit sauvegarder/restaurer errno.
 * ========================================================================== */

#include "ocsh.h"

#ifdef OCSH_READLINE
#include <readline/readline.h>
#endif

/* 1 pendant que le shell attend une ligne au clavier (repl.c le met à jour).
 * volatile sig_atomic_t : type garanti lisible/écrivable "d'un seul coup",
 * même si un signal arrive au milieu ; volatile empêche le compilateur de
 * garder une copie périmée de la valeur.                                   */
volatile sig_atomic_t g_au_prompt = 0;

/* ----------------------------------------------------------------------------
 * Gestionnaire de SIGINT (Ctrl+C) dans le SHELL.
 * Le shell ne meurt pas : il passe à la ligne, et s'il attendait une
 * commande, il réaffiche le prompt (comme bash).
 * -------------------------------------------------------------------------- */
static void gestionnaire_sigint(int sig)
{
    (void)sig;
    /* write est sûr dans un gestionnaire (printf ne l'est pas).            */
    write(STDOUT_FILENO, "\n", 1);
    if (g_au_prompt) {
#ifdef OCSH_READLINE
        /* Avec readline : effacer ce qui était tapé et redessiner le
         * prompt. C'est la méthode habituelle des shells qui utilisent
         * readline (rl_catch_signals = 0 dans history.c).                  */
        rl_on_new_line();
        rl_replace_line("", 0);
        rl_redisplay();
#else
        write(STDOUT_FILENO, OCSH_PROMPT, sizeof(OCSH_PROMPT) - 1);
#endif
        g_dernier_statut = 130;  /* comme bash : Ctrl+C au prompt -> $? = 130 */
    }
}

/* ----------------------------------------------------------------------------
 * Gestionnaire de SIGCHLD : un ou plusieurs enfants viennent de se terminer.
 * On les récupère TOUS pour qu'ils ne restent pas zombies (leçon 3) :
 *   -1      : n'importe quel enfant
 *   WNOHANG : ne pas bloquer s'il n'y en a plus
 *   boucle  : plusieurs fins d'enfants peuvent ne donner qu'UN SIGCHLD
 * -------------------------------------------------------------------------- */
static void gestionnaire_sigchld(int sig)
{
    int   sauvegarde_errno = errno;   /* waitpid peut modifier errno        */
    pid_t pid;
    int   statut;

    (void)sig;
    while ((pid = waitpid(-1, &statut, WNOHANG)) > 0)
        jobs_enfant_termine(pid);     /* noter la fin (jobs.c), sans printf */

    errno = sauvegarde_errno;
}

/* Petite fonction d'aide : installe "action" pour le signal "sig".         */
static void installer(int sig, void (*action)(int), int options)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));    /* tout mettre à zéro au départ          */
    sa.sa_handler = action;        /* SIG_DFL, SIG_IGN ou notre fonction    */
    sigemptyset(&sa.sa_mask);      /* ne bloquer aucun autre signal         */
    sa.sa_flags = options;
    sigaction(sig, &sa, NULL);     /* L'APPEL SYSTÈME qui enregistre tout   */
}

/* ----------------------------------------------------------------------------
 * Au démarrage d'ocsh (mode interactif).
 *   SA_RESTART  : si un signal interrompt un appel système (la lecture du
 *                 clavier, waitpid...), le noyau le RELANCE au lieu de le
 *                 faire échouer avec EINTR.
 *   SA_NOCLDSTOP: ne pas recevoir SIGCHLD quand un enfant est seulement
 *                 suspendu (Ctrl+Z), uniquement quand il se termine.
 * -------------------------------------------------------------------------- */
void installer_signaux_shell(int interactif)
{
    /* SIGCHLD : dans tous les modes (les & d'un script aussi).             */
    installer(SIGCHLD, gestionnaire_sigchld, SA_RESTART | SA_NOCLDSTOP);

    /* En mode script, Ctrl+C doit arrêter le script entier (comme bash) :
     * on garde donc le comportement par défaut de SIGINT et SIGQUIT.       */
    if (interactif) {
        installer(SIGINT,  gestionnaire_sigint, SA_RESTART);
        installer(SIGQUIT, SIG_IGN, 0);
        /* Ctrl+Z : ocsh n'a pas de job control complet (fg/bg). On l'ignore :
         * l'ignorance est héritée par les commandes lancées, donc elles ne
         * peuvent pas être suspendues (ocsh attendrait alors pour toujours). */
        installer(SIGTSTP, SIG_IGN, 0);
    }
}

/* ----------------------------------------------------------------------------
 * Dans l'ENFANT, entre fork et exec.
 * Pourquoi c'est nécessaire : un signal IGNORÉ reste ignoré après exec.
 * Il faut donc remettre explicitement le comportement par défaut, sinon
 * Ctrl+C ne pourrait plus arrêter la commande.
 * Une tâche en arrière-plan, elle, doit IGNORER Ctrl+C (sinon un Ctrl+C
 * tapé pour une autre commande la tuerait aussi).
 * -------------------------------------------------------------------------- */
void signaux_enfant(int arriere_plan)
{
    void (*action)(int) = arriere_plan ? SIG_IGN : SIG_DFL;

    installer(SIGINT,  action,  0);
    installer(SIGQUIT, action,  0);
    installer(SIGCHLD, SIG_DFL, 0);

    /* Le "masque" des signaux bloqués est AUSSI conservé par exec :
     * l'enfant a hérité de SIGCHLD bloqué (voir bloquer_sigchld), on le
     * débloque pour que le programme lancé fonctionne normalement.         */
    debloquer_sigchld();
}

/* ----------------------------------------------------------------------------
 * Bloquer / débloquer SIGCHLD ("mode ne pas déranger").
 * Pendant qu'ocsh lance et attend une commande au premier plan, on bloque
 * SIGCHLD : sinon le gestionnaire, avec waitpid(-1), pourrait "voler"
 * l'enfant que le shell attend, et $? serait perdu.
 * Un signal bloqué n'est pas perdu : il est délivré au déblocage.
 * -------------------------------------------------------------------------- */
void bloquer_sigchld(void)
{
    sigset_t ensemble;
    sigemptyset(&ensemble);
    sigaddset(&ensemble, SIGCHLD);
    sigprocmask(SIG_BLOCK, &ensemble, NULL);
}

void debloquer_sigchld(void)
{
    sigset_t ensemble;
    sigemptyset(&ensemble);
    sigaddset(&ensemble, SIGCHLD);
    sigprocmask(SIG_UNBLOCK, &ensemble, NULL);
}
