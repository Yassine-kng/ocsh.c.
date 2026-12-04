/* ============================================================================
 * builtins.c  —  Commandes internes (builtins) et alias d'ocsh
 * ----------------------------------------------------------------------------
 * Responsable : Membre B          Jalon 2 du sujet
 *
 * BUILTIN = commande exécutée PAR LE SHELL LUI-MÊME (une fonction C), sans
 *           fork ni exec. Obligatoire quand la commande doit modifier l'état
 *           du shell (go change SON dossier, quit l'arrête) ou lire sa
 *           mémoire (past lit l'historique).
 * ALIAS   = un autre nom pour un vrai programme : on remplace le nom
 *           (list -> ls), puis le moteur fait le fork + execvp habituel.
 *
 * Table du sujet :
 *   Builtins : go (cd)  quit (exit)  path (pwd)  say (echo)  info (help)
 *              past (history)  osinfo  [+ jobs, bonus du Membre C]
 *   Alias    : list=ls  show=cat  copy=cp  move=mv  del=rm  newdir=mkdir
 *              newfile=touch
 *
 * Tous les builtins ont la même forme :  int builtin_xxx(char **argv)
 *   argv : les mots de la commande, terminés par NULL (argv[0] = le nom)
 *   renvoie : le code de retour ($?) : 0 = succès
 * ========================================================================== */

#include "ocsh.h"

/* ============================================================================
 * PARTIE 1 : les builtins, un par un
 * ========================================================================== */

/* go [dossier] : change le dossier courant DU SHELL (équivalent de cd).
 * Sans argument : va dans le dossier personnel ($HOME).
 * POURQUOI un builtin : chdir() ne change que le dossier du processus qui
 * l'appelle. Dans un enfant, le changement disparaîtrait avec lui.         */
static int builtin_go(char **argv)
{
    const char *destination;
    char       *ancien;

    if (argv[1] != NULL && argv[2] != NULL) {
        fprintf(stderr, "ocsh: go: trop d'arguments\n");
        return 1;
    }

    if (argv[1] == NULL) {                 /* "go" tout seul -> $HOME       */
        destination = getenv("HOME");
        if (destination == NULL) {
            fprintf(stderr, "ocsh: go: HOME n'est pas défini\n");
            return 1;
        }
    } else {
        destination = argv[1];
    }

    ancien = getcwd(NULL, 0);              /* dossier actuel (pour OLDPWD)  */

    /* L'APPEL SYSTÈME qui change le dossier courant du processus ocsh.     */
    if (chdir(destination) < 0) {
        fprintf(stderr, "ocsh: go: %s: %s\n", destination, strerror(errno));
        free(ancien);
        return 1;
    }

    /* Mettre à jour les variables d'environnement PWD et OLDPWD,
     * comme le fait bash (les programmes lancés ensuite les verront).      */
    if (ancien != NULL) {
        setenv("OLDPWD", ancien, 1);
        free(ancien);
    }
    char *nouveau = getcwd(NULL, 0);
    if (nouveau != NULL) {
        setenv("PWD", nouveau, 1);
        free(nouveau);
    }
    return 0;
}

/* quit [code] : demande l'arrêt du shell (équivalent de exit).
 * On ne fait PAS exit() ici : on lève un drapeau, et la boucle REPL
 * s'arrête proprement (historique sauvegardé, mémoire libérée).
 * POURQUOI un builtin : forké, quit n'arrêterait que l'enfant.             */
static int builtin_quit(char **argv)
{
    if (argv[1] != NULL) {
        char *fin;
        long  valeur = strtol(argv[1], &fin, 10);   /* "3" -> 3              */
        if (*fin != '\0' || fin == argv[1]) {       /* ex. "quit abc"        */
            fprintf(stderr, "ocsh: quit: %s : argument numérique requis\n", argv[1]);
            g_doit_quitter = 1;
            return 2;                                /* comme bash            */
        }
        g_doit_quitter = 1;
        return (int)(valeur & 0xFF);                 /* un code vaut 0..255   */
    }
    g_doit_quitter = 1;
    return g_dernier_statut;       /* sans argument : garder le dernier $?  */
}

/* path : affiche le dossier courant (équivalent de pwd).                   */
static int builtin_path(char **argv)
{
    (void)argv;                    /* argv n'est pas utilisé ici            */

    /* getcwd(NULL, 0) : l'appel système demande au noyau le dossier
     * courant ; la mémoire est réservée automatiquement (à libérer).       */
    char *dossier = getcwd(NULL, 0);
    if (dossier == NULL) {
        perror("ocsh: path");
        return 1;
    }
    printf("%s\n", dossier);
    free(dossier);
    return 0;
}

/* say mots... : affiche ses arguments séparés par un espace (echo).        */
static int builtin_say(char **argv)
{
    int debut = 1, saut_ligne = 1;
    if (argv[1] != NULL && strcmp(argv[1], "-n") == 0) {   /* say -n : sans \n */
        saut_ligne = 0;
        debut = 2;
    }
    for (int i = debut; argv[i] != NULL; i++) {
        if (i > debut)
            printf(" ");
        printf("%s", argv[i]);
    }
    if (saut_ligne)
        printf("\n");
    return 0;
}

/* osinfo : le builtin spécial demandé par le sujet.                        */
static int builtin_osinfo(char **argv)
{
    (void)argv;
    printf("Systèmes d'Exploitation -- UIR/ESIN\n");
    return 0;
}

/* past : affiche l'historique des commandes (history.c).                   */
static int builtin_past(char **argv)
{
    (void)argv;
    historique_afficher();
    return 0;
}

/* jobs : liste les tâches en arrière-plan (jobs.c, bonus du Membre C).     */
static int builtin_jobs(char **argv)
{
    (void)argv;
    jobs_afficher();
    return 0;
}

/* export [NOM[=valeur]...] : met des variables dans l'ENVIRONNEMENT
 * (variables.c), pour que les programmes lancés ensuite en héritent.
 * Sans argument : affiche tout l'environnement.
 * POURQUOI un builtin : un enfant ne peut pas modifier l'environnement de
 * son parent (même raisonnement que go).                                   */
static int builtin_export(char **argv)
{
    extern char **environ;             /* tableau global des "NOM=valeur"  */
    int code = 0;

    if (argv[1] == NULL) {
        for (char **e = environ; *e != NULL; e++)
            printf("export %s\n", *e);
        return 0;
    }

    for (int i = 1; argv[i] != NULL; i++) {
        char *egal = strchr(argv[i], '=');
        char *nom  = (egal != NULL) ? strndup(argv[i], egal - argv[i])
                                    : xstrdup(argv[i]);
        if (!nom_variable_valide(nom)) {
            fprintf(stderr, "ocsh: export: '%s': identifiant non valide\n",
                    argv[i]);
            code = 1;
        } else {
            variable_exporter(nom, (egal != NULL) ? egal + 1 : NULL);
        }
        free(nom);
    }
    return code;
}

static int builtin_info(char **argv);   /* écrite plus bas (elle lit la table) */

/* ============================================================================
 * PARTIE 2 : la TABLE des builtins
 * ----------------------------------------------------------------------------
 * Chaque ligne associe un NOM à une FONCTION. Pour ajouter un builtin
 * (par exemple "export" à l'étape 5), il suffit d'ajouter une ligne ici.
 *
 * "int (*fonction)(char **)" est un POINTEUR DE FONCTION : une variable qui
 * contient l'adresse d'une fonction. On peut ensuite l'appeler comme une
 * fonction normale :  table[i].fonction(argv)
 * ========================================================================== */

typedef struct {
    const char *nom;                    /* ce que l'utilisateur tape          */
    int (*fonction)(char **argv);       /* la fonction C à appeler            */
    const char *aide;                   /* une ligne d'aide pour "info"       */
} Builtin;

static const Builtin TABLE_BUILTINS[] = {
    { "go",     builtin_go,     "go [dossier]    changer de dossier (cd)"     },
    { "quit",   builtin_quit,   "quit [code]     quitter ocsh (exit)"         },
    { "path",   builtin_path,   "path            afficher le dossier (pwd)"   },
    { "say",    builtin_say,    "say texte...    afficher du texte (echo)"    },
    { "info",   builtin_info,   "info            afficher cette aide (help)"  },
    { "past",   builtin_past,   "past            historique (history)"        },
    { "osinfo", builtin_osinfo, "osinfo          informations du cours"       },
    { "jobs",   builtin_jobs,   "jobs            tâches en arrière-plan"      },
    { "export", builtin_export, "export NOM=val  variable d'environnement"    },
    { NULL,     NULL,           NULL }      /* marqueur de fin de table       */
};

/* ============================================================================
 * PARTIE 3 : la TABLE des alias
 * ========================================================================== */

typedef struct {
    const char *alias;      /* nom ocsh                                       */
    const char *programme;  /* vrai programme Linux                           */
} Alias;

static const Alias TABLE_ALIAS[] = {
    { "list",    "ls"    },
    { "show",    "cat"   },
    { "copy",    "cp"    },
    { "move",    "mv"    },
    { "del",     "rm"    },
    { "newdir",  "mkdir" },
    { "newfile", "touch" },
    { NULL,      NULL    }
};

/* info : affiche l'aide (elle parcourt les deux tables).                   */
static int builtin_info(char **argv)
{
    (void)argv;
    printf("ocsh — mini-shell en C (UIR/ESIN)\n\n");
    printf("Commandes internes :\n");
    for (int i = 0; TABLE_BUILTINS[i].nom != NULL; i++)
        printf("  %s\n", TABLE_BUILTINS[i].aide);

    printf("\nAlias :\n");
    for (int i = 0; TABLE_ALIAS[i].alias != NULL; i++)
        printf("  %-8s -> %s\n", TABLE_ALIAS[i].alias, TABLE_ALIAS[i].programme);

    printf("\nOpérateurs : cmd1 -> cmd2 (pipe)   > >> < (redirections)   "
           "& (arrière-plan)\n");
    printf("Variables  : NOM=valeur   $NOM ${NOM} $? $! $$   $(commande)\n");
    return 0;
}

/* ============================================================================
 * PARTIE 4 : les fonctions utilisées par le moteur (executor.c)
 * ========================================================================== */

/* Renvoie l'adresse de la ligne de la table qui porte ce nom, ou NULL.     */
static const Builtin *chercher_builtin(const char *nom)
{
    for (int i = 0; TABLE_BUILTINS[i].nom != NULL; i++)
        if (strcmp(TABLE_BUILTINS[i].nom, nom) == 0)
            return &TABLE_BUILTINS[i];
    return NULL;
}

/* 1 si "nom" est un builtin, 0 sinon.                                      */
int est_builtin(const char *nom)
{
    return chercher_builtin(nom) != NULL;
}

/* Exécute le builtin de la commande et renvoie son code de retour.         */
int executer_builtin(Commande *cmd)
{
    const Builtin *b = chercher_builtin(cmd->argv[0]);
    if (b == NULL)
        return 127;
    return b->fonction(cmd->argv);   /* appel via le pointeur de fonction   */
}

/* Pour la complétion par Tab (history.c) : renvoie le i-ème nom de
 * commande connu (builtins puis alias), ou NULL quand il n'y en a plus.    */
const char *nom_commande_numero(int i)
{
    int nb_builtins = 0;
    while (TABLE_BUILTINS[nb_builtins].nom != NULL)
        nb_builtins++;

    if (i < nb_builtins)
        return TABLE_BUILTINS[i].nom;

    i -= nb_builtins;                       /* ensuite : la table des alias */
    for (int k = 0; TABLE_ALIAS[k].alias != NULL; k++)
        if (k == i)
            return TABLE_ALIAS[k].alias;
    return NULL;
}

/* Si argv[0] est un alias, le remplace par le vrai programme.
 * Seul le PREMIER mot change : "list -l" devient "ls -l".                  */
void appliquer_alias(Commande *cmd)
{
    for (int i = 0; TABLE_ALIAS[i].alias != NULL; i++) {
        if (strcmp(cmd->argv[0], TABLE_ALIAS[i].alias) == 0) {
            free(cmd->argv[0]);                       /* l'ancien nom       */
            cmd->argv[0] = xstrdup(TABLE_ALIAS[i].programme);
            return;
        }
    }
}
