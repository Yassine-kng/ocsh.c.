/* ============================================================================
 * ocsh.h  —  Fichier d'en-tête COMMUN à tout le projet ocsh
 * ----------------------------------------------------------------------------
 * Responsable : Membre A (chef d'intégration)
 *
 * Rôle de ce fichier :
 *   - Il contient les "cartes de visite" (déclarations) de toutes les
 *     fonctions que les fichiers .c se partagent.
 *   - Chaque fichier .c fait   #include "ocsh.h"   pour connaître ces
 *     fonctions et ces variables, même si elles sont écrites ailleurs.
 *
 * Règle d'équipe : seul le Membre A modifie ce fichier. Si un autre membre
 * a besoin d'une nouvelle fonction partagée, il le demande au Membre A.
 * ========================================================================== */

/* "Garde d'inclusion" : empêche que ce fichier soit lu deux fois dans le même
 * .c (sinon le compilateur verrait tout en double et afficherait des erreurs). */
#ifndef OCSH_H
#define OCSH_H

/* ---------- Bibliothèques standard utilisées partout -------------------- */
#include <stdio.h>      /* printf, fprintf, getline, perror, fflush         */
#include <stdlib.h>     /* malloc, free, exit                               */
#include <string.h>     /* strcmp, strtok, strerror                         */
#include <unistd.h>     /* fork, execvp, _exit, chdir...  (appels système)  */
#include <errno.h>      /* errno : numéro de la dernière erreur             */
#include <sys/types.h>  /* le type pid_t (un numéro de processus)           */
#include <sys/wait.h>   /* waitpid, WIFEXITED, WEXITSTATUS...               */
#include <fcntl.h>      /* open et ses options O_RDONLY, O_CREAT...         */
#include <signal.h>     /* sigaction, sigprocmask, SIGINT, SIGCHLD...       */

/* ---------- Constantes ---------------------------------------------------- */
#define OCSH_PROMPT    "ocsh> "   /* le texte affiché avant chaque commande  */

/* ---------- Variables globales partagées (définies dans main.c) ----------
 * "extern" veut dire : "cette variable existe, mais elle est créée dans un
 * autre fichier .c". Ici on l'annonce seulement, on ne la crée pas.        */
extern int   g_dernier_statut;  /* code de retour de la dernière commande ($?) */
extern int   g_doit_quitter;    /* passe à 1 quand l'utilisateur tape "quit"   */
extern pid_t g_dernier_pid_ap;  /* PID du dernier processus lancé avec & ($!) */

/* ---------- utils.c (Membre A) : petits outils mémoire pour tout le monde -
 * Versions "sûres" de realloc et strdup : si la mémoire manque, elles
 * affichent une erreur et arrêtent ocsh, au lieu de renvoyer NULL.
 * Tout le monde peut les utiliser : plus besoin de tester NULL partout.    */
void *xrealloc(void *ptr, size_t taille);
char *xstrdup(const char *s);

/* ---------- repl.c (Membre A) : la boucle Lire -> Exécuter -> Recommencer - */
int  boucle_repl(void);

/* ---------- lexer.c (Membre A) : découper une ligne en TOKENS -------------
 * Un token est un "morceau typé" de la ligne : un mot, ou un opérateur.
 *   say "hello world" > f.txt
 *   -> [MOT say] [MOT hello world] [REDIR_OUT] [MOT f.txt]                  */

/* enum : une liste de noms pour des valeurs entières (0, 1, 2...).
 * Plus lisible que d'écrire des nombres "magiques" dans le code.           */
typedef enum {
    TOK_MOT,           /* un mot : ls, -l, f.txt, "hello world"...           */
    TOK_PIPE,          /* ->   (notre pipe, à la place de |)                 */
    TOK_REDIR_IN,      /* <    lire depuis un fichier                        */
    TOK_REDIR_OUT,     /* >    écrire dans un fichier (en l'écrasant)        */
    TOK_REDIR_APPEND,  /* >>   écrire à la fin d'un fichier                  */
    TOK_ARRIERE_PLAN   /* &    lancer en arrière-plan                        */
} TypeToken;

/* struct : regroupe plusieurs informations dans une seule "fiche".         */
typedef struct {
    TypeToken  type;   /* quel genre de token                                */
    char      *texte;  /* le texte du mot (NULL pour un opérateur)           */
} Token;

/* La liste de tous les tokens d'une ligne. Le tableau grandit tout seul
 * (realloc) si la ligne contient beaucoup de tokens.                       */
typedef struct {
    Token *tokens;     /* le tableau de tokens                               */
    int    nb;         /* combien de cases sont remplies                     */
    int    capacite;   /* combien de cases sont réservées en mémoire         */
} ListeTokens;

/* Découpe "ligne" en tokens. Renvoie 0 si tout va bien, -1 si erreur de
 * syntaxe (guillemet non fermé). La liste doit être libérée ensuite.       */
int  lexer(const char *ligne, ListeTokens *liste);
void liberer_tokens(ListeTokens *liste);
void afficher_tokens(const ListeTokens *liste);   /* pour déboguer / démo   */
const char *nom_operateur(TypeToken type);        /* TOK_PIPE -> "->"       */

/* ---------- parser.c (Membre A) : organiser les tokens en STRUCTURES ------
 * Exemple :   show f.txt -> wc -l > out.txt &
 *
 *   Pipeline
 *   ├── commandes[0] : argv = {"show", "f.txt", NULL}
 *   ├── commandes[1] : argv = {"wc", "-l", NULL}
 *   │                  redirections = { > "out.txt" }
 *   └── arriere_plan = 1
 *
 * Ce sont CES structures que le moteur d'exécution (étape 4) utilise :
 *   - Membre B : lit commande->redirs pour faire open + dup2
 *   - Membre C : lit pipeline->nb_commandes pour créer les pipes,
 *                et pipeline->arriere_plan pour le &                       */

/* Une redirection : son type (<, > ou >>) et le nom du fichier.            */
typedef struct {
    TypeToken  type;      /* TOK_REDIR_IN, TOK_REDIR_OUT ou TOK_REDIR_APPEND */
    char      *fichier;   /* nom du fichier, par exemple "out.txt"          */
} Redirection;

/* Une commande simple : ses mots (argv) et ses redirections.              */
typedef struct {
    char        **argv;        /* {"wc", "-l", NULL} : prêt pour execvp     */
    int           argc;        /* nombre de mots (sans compter le NULL)     */
    int           cap_argv;    /* cases réservées dans argv                 */
    Redirection  *redirs;      /* tableau des redirections                  */
    int           nb_redirs;   /* combien de redirections                   */
    int           cap_redirs;  /* cases réservées dans redirs               */
} Commande;

/* Un pipeline : une ou plusieurs commandes reliées par ->                  */
typedef struct {
    Commande *commandes;      /* tableau des commandes, dans l'ordre       */
    int       nb_commandes;   /* 1 = commande simple, 2+ = vrai pipeline   */
    int       cap_commandes;  /* cases réservées                           */
    int       arriere_plan;   /* 1 si la ligne se termine par &            */
    char     *texte;          /* la ligne d'origine (pour "[1] Done ...")  */
} Pipeline;

/* Construit le pipeline à partir des tokens. Renvoie 0 si la syntaxe est
 * correcte, -1 sinon (le message d'erreur est déjà affiché).
 * Le pipeline fait ses PROPRES copies des textes : on peut libérer les
 * tokens juste après.                                                      */
int  parser(const ListeTokens *liste, Pipeline *pipeline);
void liberer_pipeline(Pipeline *pipeline);
void afficher_pipeline(const Pipeline *pipeline); /* pour déboguer / démo   */

/* ---------- expand.c (Membre D) : expansion de $ et ` ---------------------
 * Le lexer appelle developper_special() quand il rencontre '$' ou '`' hors
 * des guillemets simples. Elle fabrique le texte de remplacement
 * (*resultat, alloué avec malloc) et renvoie le nombre de caractères
 * consommés. Formes gérées : $VAR ${VAR} $? $! $$ $(...) `...`           */
int   developper_special(const char *p, char **resultat);
char *substitution_commande(const char *commande);  /* sortie de $(...)  */

/* ---------- variables.c (Membre D) : variables, export, .ocshrc ---------- */
const char *variable_lire(const char *nom);          /* locale puis env   */
void  variable_definir(const char *nom, const char *valeur);  /* NOM=val  */
void  variable_exporter(const char *nom, const char *valeur); /* export   */
int   nom_variable_valide(const char *nom);          /* lettres, _, chiffres */
int   est_affectation(const char *mot);              /* "NOM=valeur" ?    */
void  affectation_appliquer(const char *mot);        /* exécute NOM=valeur */
void  variables_liberer(void);
void  charger_ocshrc(void);                          /* ~/.ocshrc          */

/* ---------- script.c (Membre A) : mode script, if / while / for --------- */
int   executer_fichier(const char *chemin);  /* mode script, .ocshrc     */
int   executer_lignes(char **lignes, int nb);/* blocs if/while/for       */
int   profondeur_ligne(const char *ligne);   /* +1 if/while/for, -1 fi/done */
int   commence_par_mot_cle(const char *ligne);

/* ---------- executor.c (Membre A) : exécuter les commandes ---------------- */
int  executer_ligne(char *ligne);       /* point d'entrée unique pour 1 ligne */
int  executer_pipeline(Pipeline *p);    /* exécute un pipeline déjà analysé   */
int  decoder_statut(int statut);        /* statut waitpid -> code pour $?     */

/* ---------- builtins.c (Membre B) : commandes internes et alias ----------- */
int  est_builtin(const char *nom);          /* 1 si "nom" est un builtin      */
int  executer_builtin(Commande *cmd);       /* lance le builtin -> son code   */
void appliquer_alias(Commande *cmd);        /* list -> ls, show -> cat...     */
const char *nom_commande_numero(int i);     /* i-ème nom (complétion), NULL=fin */

/* ---------- redirect.c (Membre B) : redirections < > >> ------------------- */
int  appliquer_redirections(const Commande *cmd);  /* 0 = ok, -1 = erreur    */
void sauvegarder_fds(int sauvegarde[3]);    /* copie de secours de 0, 1, 2   */
void restaurer_fds(int sauvegarde[3]);      /* remet 0, 1, 2 comme avant     */

/* ---------- history.c (Membre B) : historique, readline, complétion ------
 * readline est activée par le Makefile (option -DOCSH_READLINE). Sans elle
 * (make READLINE=0), ocsh lit le clavier avec getline : pas de flèches.   */
void  historique_ajouter(const char *ligne);
void  historique_afficher(void);
void  historique_charger(void);              /* lit ~/.ocsh_history       */
void  historique_sauvegarder(void);          /* écrit ~/.ocsh_history     */
void  historique_liberer(void);
void  readline_initialiser(void);            /* complétion par Tab        */
char *lire_ligne_clavier(const char *prompt);/* NULL = Ctrl+D            */

/* ---------- signals.c (Membre C) : SIGINT, SIGQUIT, SIGCHLD -------------- */
extern volatile sig_atomic_t g_au_prompt;  /* 1 pendant la lecture du clavier */
void installer_signaux_shell(int interactif); /* au démarrage d'ocsh         */
void signaux_enfant(int arriere_plan);     /* dans l'enfant, avant exec      */
void bloquer_sigchld(void);                /* "ne pas déranger"              */
void debloquer_sigchld(void);

/* ---------- jobs.c (Membre C) : tâches en arrière-plan (&) --------------- */
int  jobs_ajouter(const pid_t *pids, int nb_pids, const char *texte);
void jobs_enfant_termine(pid_t pid);       /* appelé par le gestionnaire     */
void jobs_afficher_termines(void);         /* "[1]+ Done ..." avant le prompt */
void jobs_afficher(void);                  /* le builtin "jobs"              */
void jobs_mode_script(void);               /* mode script : tâches silencieuses */
int  jobs_est_silencieux(void);

#endif /* OCSH_H */
