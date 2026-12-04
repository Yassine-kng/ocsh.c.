/* ============================================================================
 * executor.c  —  Le moteur d'exécution d'ocsh
 * ----------------------------------------------------------------------------
 * Responsable : Membre A (intégration des parties de B et C)
 * Jalons 1 à 3 : fork / execvp / waitpid, builtins, redirections, pipes, &
 *
 * executer_ligne() est la fonction UNIQUE qui exécute une ligne de commande.
 * Le REPL l'appelle ; plus tard, .ocshrc, le mode script et la substitution
 * $(...) l'appelleront aussi.
 *
 * Le trajet d'une ligne :
 *
 *   "show f.txt -> wc -l"
 *        │  lexer()   (lexer.c)
 *        ▼
 *   [MOT show] [MOT f.txt] [PIPE] [MOT wc] [MOT -l]
 *        │  parser()  (parser.c)
 *        ▼
 *   Pipeline { cmd1: show f.txt   cmd2: wc -l }
 *        │  executer_pipeline()   (ici)
 *        ▼
 *   alias -> builtin dans le shell ?  sinon : pipe + fork + execvp + waitpid
 * ========================================================================== */

#include "ocsh.h"

/* ============================================================================
 * PARTIE 1 : d'une ligne de texte à un Pipeline
 * ========================================================================== */

int executer_ligne(char *ligne)
{
    ListeTokens liste;       /* les tokens de la ligne                      */
    Pipeline    pipeline;    /* la structure construite par le parser      */
    int         resultat;

    /* 1. Analyse LEXICALE : découper la ligne en tokens (lexer.c).
     *    Erreur (guillemet non fermé) : $? = 2, comme bash.                */
    if (lexer(ligne, &liste) < 0) {
        g_dernier_statut = 2;
        return g_dernier_statut;
    }

    /* Mode débogage : OCSH_DEBUG=1 ./ocsh affiche tokens et pipeline.      */
    if (getenv("OCSH_DEBUG") != NULL)
        afficher_tokens(&liste);

    /* 2. Ligne vide ou commentaire seul : rien à faire, $? ne change pas.  */
    if (liste.nb == 0) {
        liberer_tokens(&liste);
        return g_dernier_statut;
    }

    /* 3. Analyse SYNTAXIQUE : ranger les tokens dans un Pipeline.
     *    Le parser a ses propres copies : on libère les tokens tout de suite. */
    resultat = parser(&liste, &pipeline);
    liberer_tokens(&liste);

    if (resultat < 0) {               /* erreur de syntaxe : rien n'est lancé */
        g_dernier_statut = 2;
        return g_dernier_statut;
    }

    pipeline.texte = xstrdup(ligne);  /* pour "[1]+ Done ..."               */

    if (getenv("OCSH_DEBUG") != NULL)
        afficher_pipeline(&pipeline);

    /* 4. EXÉCUTION, puis on range le code de retour dans $?.              */
    g_dernier_statut = executer_pipeline(&pipeline);

    /* 5. Rendre la mémoire du pipeline.                                   */
    liberer_pipeline(&pipeline);
    return g_dernier_statut;
}

/* ============================================================================
 * PARTIE 2 : outils
 * ========================================================================== */

/* Transforme le "statut" rempli par waitpid en code pour $?.              */
int decoder_statut(int statut)
{
    if (WIFEXITED(statut))              /* fin normale (exit / return)      */
        return WEXITSTATUS(statut);     /*  -> 0, 1, 127...                 */
    if (WIFSIGNALED(statut))            /* tué par un signal (Ctrl+C...)    */
        return 128 + WTERMSIG(statut);  /*  -> 128 + n° du signal (130)     */
    return 1;
}

/* ----------------------------------------------------------------------------
 * Exécute un BUILTIN directement DANS le shell (sans fork).
 * Utilisé quand la ligne est un builtin seul, au premier plan : c'est
 * indispensable pour go et quit (leçon 4).
 * S'il y a des redirections (say hello > f.txt), on rebranche les prises
 * DU SHELL, donc il faut les sauvegarder avant et les restaurer après.
 * -------------------------------------------------------------------------- */
static int executer_builtin_dans_shell(Commande *cmd)
{
    int sauvegarde[3];
    int code;

    if (cmd->nb_redirs > 0) {
        sauvegarder_fds(sauvegarde);              /* ① copie de secours     */
        if (appliquer_redirections(cmd) < 0) {    /* ② rebrancher           */
            restaurer_fds(sauvegarde);            /*    erreur : on annule  */
            return 1;
        }
    }

    code = executer_builtin(cmd);                 /* ③ exécuter             */

    if (cmd->nb_redirs > 0)
        restaurer_fds(sauvegarde);                /* ④ tout remettre        */
    else
        fflush(stdout);

    return code;
}

/* ----------------------------------------------------------------------------
 * Ce que fait l'ENFANT après le fork, pour la commande n° i du pipeline.
 * C'est le fameux "moment de préparation" entre fork et exec (leçon 2) :
 *   ① signaux   ② pipes   ③ redirections   ④ exec (ou builtin)
 * Cette fonction ne revient JAMAIS : elle finit par exec ou _exit.
 * -------------------------------------------------------------------------- */
static void executer_dans_enfant(Pipeline *p, int i, int entree_precedente,
                                 int tube[2])
{
    Commande *cmd     = &p->commandes[i];
    int       dernier = (i == p->nb_commandes - 1);

    /* ① SIGNAUX : Ctrl+C doit tuer la commande (défaut), sauf en & (ignoré). */
    signaux_enfant(p->arriere_plan);

    /* ② PIPES (leçon 6).
     *   Entrée : si une commande précède, lire depuis le tuyau précédent.  */
    if (entree_precedente != -1) {
        dup2(entree_precedente, STDIN_FILENO);
        close(entree_precedente);
    } else if (p->arriere_plan) {
        /* Une tâche en & ne doit pas voler le clavier au shell :
         * son entrée devient /dev/null (un fichier toujours vide).         */
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) {
            dup2(nul, STDIN_FILENO);
            close(nul);
        }
    }
    /*   Sortie : si une commande suit, écrire dans le nouveau tuyau.       */
    if (!dernier) {
        close(tube[0]);                    /* on ne lit pas notre tuyau      */
        dup2(tube[1], STDOUT_FILENO);
        close(tube[1]);
    }

    /* ③ REDIRECTIONS (après les pipes : une redirection explicite gagne).  */
    if (appliquer_redirections(cmd) < 0)
        _exit(1);

    /* ④a Un builtin dans un pipeline (say hello -> wc -c) tourne ici,
     *     dans l'enfant, comme les autres commandes.                       */
    if (est_builtin(cmd->argv[0])) {
        int code = executer_builtin(cmd);
        fflush(stdout);
        _exit(code);
    }

    /* ④b Programme externe : execvp remplace l'image du processus.
     *     S'il réussit, il ne revient JAMAIS.                              */
    execvp(cmd->argv[0], cmd->argv);

    /* Si on arrive ici, execvp a échoué : errno dit pourquoi.              */
    if (errno == ENOENT) {
        fprintf(stderr, "ocsh: %s: command not found\n", cmd->argv[0]);
        _exit(127);
    }
    fprintf(stderr, "ocsh: %s: %s\n", cmd->argv[0], strerror(errno));
    _exit(126);
    /* _exit et pas exit : ne pas vider une 2e fois les tampons de printf
     * copiés du parent. Et l'enfant DOIT sortir, sinon il continuerait
     * la boucle REPL : on aurait deux ocsh.                                */
}

/* ============================================================================
 * PARTIE 3 : exécuter un Pipeline
 * ========================================================================== */

/* ----------------------------------------------------------------------------
 * Lance les N commandes du pipeline dans N processus reliés par N-1 tuyaux.
 *
 *   A -> B -> C       A ──tube1──► B ──tube2──► C ──► écran
 *
 * La variable "entree_precedente" retient le bout LECTURE du tuyau
 * précédent : c'est l'entrée de la commande suivante.
 * -------------------------------------------------------------------------- */
static int lancer_processus(Pipeline *p)
{
    int   n = p->nb_commandes;
    pid_t pids[n];                  /* les PID des enfants, dans l'ordre    */
    int   nb_lances = 0;            /* combien d'enfants ont été créés      */
    int   entree_precedente = -1;   /* -1 = pas de tuyau avant              */
    int   tube[2] = { -1, -1 };     /* tube[0] = lecture, tube[1] = écriture */
    int   code = 0;

    /* "Ne pas déranger" : SIGCHLD reste en attente jusqu'à ce qu'on ait
     * récupéré nous-mêmes nos enfants (et enregistré une tâche en &).     */
    bloquer_sigchld();

    for (int i = 0; i < n; i++) {
        int dernier = (i == n - 1);

        /* 1. Un nouveau tuyau entre la commande i et la commande i+1.     */
        if (!dernier && pipe(tube) < 0) {
            perror("ocsh: pipe");
            code = 1;
            break;
        }

        /* 2. Créer le processus de la commande i.
         *    fflush AVANT fork : sinon un texte encore dans le tampon de
         *    printf serait copié dans l'enfant et affiché deux fois.      */
        fflush(stdout);
        pid_t pid = fork();
        if (pid < 0) {
            perror("ocsh: fork");
            if (!dernier) {
                close(tube[0]);
                close(tube[1]);
            }
            code = 1;
            break;
        }

        if (pid == 0)                          /* ENFANT : ne revient pas   */
            executer_dans_enfant(p, i, entree_precedente, tube);

        /* 3. PARENT : noter le PID et fermer les bouts qu'il n'utilise pas.
         *    RÈGLE D'OR (leçon 6) : sinon wc n'a jamais la fin de fichier
         *    et le shell se bloque.                                       */
        pids[nb_lances++] = pid;

        if (entree_precedente != -1)
            close(entree_precedente);          /* déjà donné à l'enfant i   */
        if (!dernier) {
            close(tube[1]);                    /* l'enfant i écrit dedans   */
            entree_precedente = tube[0];       /* l'enfant i+1 lira dedans  */
        }
    }

    /* En cas d'erreur au milieu de la boucle : fermer le dernier bout.    */
    if (code != 0 && entree_precedente != -1)
        close(entree_precedente);

    /* ---- Arrière-plan (&) : on N'ATTEND PAS --------------------------- */
    if (p->arriere_plan && nb_lances > 0) {
        int numero = jobs_ajouter(pids, nb_lances, p->texte);
        g_dernier_pid_ap = pids[nb_lances - 1];        /* pour $!         */
        if (numero > 0 && !jobs_est_silencieux())   /* pas de "[1] pid" en script */
            printf("[%d] %d\n", numero, (int)g_dernier_pid_ap);
        fflush(stdout);
        debloquer_sigchld();    /* le gestionnaire pourra les récupérer    */
        return code;
    }

    /* ---- Premier plan : attendre TOUS les enfants (pas de zombie) ----- */
    for (int i = 0; i < nb_lances; i++) {
        int statut;
        while (waitpid(pids[i], &statut, 0) < 0) {
            if (errno != EINTR) {              /* EINTR : interrompu, on    */
                perror("ocsh: waitpid");       /* recommence                */
                break;
            }
        }
        /* Le code d'un pipeline est celui de la DERNIÈRE commande.        */
        if (i == n - 1 && code == 0)
            code = decoder_statut(statut);
    }

    debloquer_sigchld();
    return code;
}

/* ----------------------------------------------------------------------------
 * executer_pipeline : le point d'entrée de l'étape 4.
 * -------------------------------------------------------------------------- */
int executer_pipeline(Pipeline *p)
{
    Commande *premiere = &p->commandes[0];

    /* 0. Affectations "NOM=valeur" (jalon 4). Comme go, elles modifient
     *    l'état du SHELL : on les traite ici, sans fork.
     *    Ex. :  X=5     NOM="Ali Benali"     A=1 B=2                      */
    if (p->nb_commandes == 1 && !p->arriere_plan
        && est_affectation(premiere->argv[0])) {
        for (int i = 0; i < premiere->argc; i++) {
            if (!est_affectation(premiere->argv[i])) {
                fprintf(stderr, "ocsh: %s : une affectation ne peut pas être "
                                "suivie d'une commande\n", premiere->argv[i]);
                return 1;
            }
        }
        for (int i = 0; i < premiere->argc; i++)
            affectation_appliquer(premiere->argv[i]);
        return 0;
    }

    /* 1. Alias : list -> ls, show -> cat... pour CHAQUE commande.          */
    for (int i = 0; i < p->nb_commandes; i++)
        appliquer_alias(&p->commandes[i]);

    /* 2. Un builtin SEUL au premier plan s'exécute DANS le shell :
     *    c'est ce qui permet à go de changer le dossier d'ocsh et à quit
     *    de l'arrêter (leçon 4).                                           */
    if (p->nb_commandes == 1 && !p->arriere_plan
        && est_builtin(p->commandes[0].argv[0]))
        return executer_builtin_dans_shell(&p->commandes[0]);

    /* 3. Tout le reste : des processus (fork / pipe / execvp / waitpid).   */
    return lancer_processus(p);
}
