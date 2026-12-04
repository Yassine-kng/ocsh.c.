/* ============================================================================
 * jobs.c  —  Les tâches en arrière-plan (&)
 * ----------------------------------------------------------------------------
 * Responsable : Membre C          Jalon 3 : "arrière-plan &"
 *
 * Quand on tape "sleep 10 &", ocsh ne fait PAS waitpid : il note la tâche
 * ici et redonne le prompt tout de suite. Plus tard :
 *   - le gestionnaire de SIGCHLD récupère l'enfant terminé (pas de zombie)
 *     et appelle jobs_enfant_termine(pid) ;
 *   - juste avant le prompt suivant, jobs_afficher_termines() affiche
 *       [1]+  Done                    sleep 10
 *
 * IMPORTANT : jobs_enfant_termine() est appelée DEPUIS un gestionnaire de
 * signal. Elle ne fait donc ni printf ni malloc : elle met juste un
 * compteur à jour dans un tableau de taille FIXE.
 * ========================================================================== */

#include "ocsh.h"

#define MAX_JOBS      32     /* nombre maximum de tâches en même temps      */
#define MAX_PIDS_JOB  16     /* un pipeline en & peut avoir plusieurs PID   */
#define MAX_TEXTE     256    /* longueur maximum du texte affiché           */

typedef struct {
    int   utilise;                  /* 1 si cette case contient une tâche   */
    pid_t pids[MAX_PIDS_JOB];       /* les processus de la tâche            */
    int   nb_pids;
    int   nb_termines;              /* combien sont déjà terminés           */
    char  texte[MAX_TEXTE];         /* la commande, ex. "sleep 10"          */
} Job;

static Job g_jobs[MAX_JOBS];        /* tableau fixe : pas de malloc         */

/* En mode script il n'y a pas de prompt : personne n'annonce "Done". Les
 * cases des tâches terminées sont alors libérées en silence, sinon la table
 * (32 cases) se remplirait après 32 commandes "&".                         */
static int g_silencieux = 0;
void jobs_mode_script(void)    { g_silencieux = 1; }
int  jobs_est_silencieux(void) { return g_silencieux; }

/* ----------------------------------------------------------------------------
 * Enregistre une nouvelle tâche. Renvoie son numéro ([1], [2]...), ou -1.
 * Appelée avec SIGCHLD BLOQUÉ (voir executor.c) : le gestionnaire ne peut
 * pas s'exécuter pendant qu'on remplit la case.
 * -------------------------------------------------------------------------- */
int jobs_ajouter(const pid_t *pids, int nb_pids, const char *texte)
{
    if (g_silencieux) {                 /* recycler les tâches finies        */
        for (int i = 0; i < MAX_JOBS; i++)
            if (g_jobs[i].utilise && g_jobs[i].nb_termines >= g_jobs[i].nb_pids)
                g_jobs[i].utilise = 0;
    }
    for (int i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].utilise) {
            Job *j = &g_jobs[i];

            j->nb_pids = (nb_pids > MAX_PIDS_JOB) ? MAX_PIDS_JOB : nb_pids;
            for (int k = 0; k < j->nb_pids; k++)
                j->pids[k] = pids[k];
            j->nb_termines = 0;

            /* Copier le texte sans le "&" final ni les espaces de fin.     */
            snprintf(j->texte, MAX_TEXTE, "%s", texte);
            size_t n = strlen(j->texte);
            while (n > 0 && (j->texte[n - 1] == ' ' || j->texte[n - 1] == '&'
                             || j->texte[n - 1] == '\t'))
                j->texte[--n] = '\0';

            j->utilise = 1;
            return i + 1;               /* numéro affiché : case 0 -> [1]   */
        }
    }
    fprintf(stderr, "ocsh: trop de tâches en arrière-plan\n");
    return -1;
}

/* ----------------------------------------------------------------------------
 * Appelée par le gestionnaire de SIGCHLD pour chaque enfant récupéré.
 * Sûre dans un gestionnaire : seulement des comparaisons et un compteur.
 * -------------------------------------------------------------------------- */
void jobs_enfant_termine(pid_t pid)
{
    for (int i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].utilise)
            continue;
        for (int k = 0; k < g_jobs[i].nb_pids; k++) {
            if (g_jobs[i].pids[k] == pid) {
                g_jobs[i].nb_termines++;
                return;
            }
        }
    }
}

/* ----------------------------------------------------------------------------
 * Avant chaque prompt : annoncer les tâches terminées, puis libérer leur case.
 * On bloque SIGCHLD pendant le parcours pour lire un tableau stable.
 * -------------------------------------------------------------------------- */
void jobs_afficher_termines(void)
{
    bloquer_sigchld();
    for (int i = 0; i < MAX_JOBS; i++) {
        Job *j = &g_jobs[i];
        if (j->utilise && j->nb_termines >= j->nb_pids) {
            printf("[%d]+  Done                    %s\n", i + 1, j->texte);
            j->utilise = 0;
        }
    }
    fflush(stdout);
    debloquer_sigchld();
}

/* Le builtin "jobs" : liste les tâches en cours ou terminées.              */
void jobs_afficher(void)
{
    bloquer_sigchld();
    for (int i = 0; i < MAX_JOBS; i++) {
        Job *j = &g_jobs[i];
        if (j->utilise)
            printf("[%d]   %-22s  %s\n", i + 1,
                   (j->nb_termines >= j->nb_pids) ? "Done" : "Running",
                   j->texte);
    }
    debloquer_sigchld();
}
