/* ============================================================================
 * parser.c  —  Analyse syntaxique : des TOKENS aux STRUCTURES
 * ----------------------------------------------------------------------------
 * Responsable : Membre A
 *
 * Le lexer a découpé la ligne en tokens. Le parser vérifie que ces tokens
 * sont dans un ordre CORRECT (la "grammaire") et les range dans des
 * structures faciles à exécuter.
 *
 * LA GRAMMAIRE D'OCSH (ce qu'une ligne a le droit de contenir) :
 *
 *   pipeline    :=  commande  ( "->" commande )*  [ "&" ]
 *   commande    :=  ( MOT | redirection )+     avec au moins un MOT
 *   redirection :=  ( "<" | ">" | ">>" )  MOT
 *
 * Lecture : un pipeline est une commande, suivie de zéro ou plusieurs
 * "-> commande", et éventuellement d'un & tout à la fin. Une commande
 * contient des mots et des redirections, dans n'importe quel ordre.
 * Après <, > ou >>, il faut OBLIGATOIREMENT un mot (le nom du fichier).
 *
 * Exemples d'erreurs détectées (=> $? = 2, rien n'est exécuté) :
 *   "-> wc"          pipe sans commande avant
 *   "ls ->"          pipe sans commande après
 *   "ls -> -> wc"    deux pipes de suite
 *   "say >"          redirection sans nom de fichier
 *   "ls & wc"        & ailleurs qu'à la fin
 * ========================================================================== */

#include "ocsh.h"

/* ============================================================================
 * PARTIE 1 : remplir une Commande
 * ========================================================================== */

/* Prépare une commande vide : argv = {NULL}, aucune redirection.          */
static void initialiser_commande(Commande *cmd)
{
    cmd->cap_argv   = 4;
    cmd->argv       = xrealloc(NULL, cmd->cap_argv * sizeof(char *));
    cmd->argv[0]    = NULL;        /* argv est TOUJOURS terminé par NULL    */
    cmd->argc       = 0;
    cmd->redirs     = NULL;
    cmd->nb_redirs  = 0;
    cmd->cap_redirs = 0;
}

/* Ajoute un mot à la fin de argv, en gardant le NULL final.
 *   avant : {"wc", NULL}       après : {"wc", "-l", NULL}                  */
static void ajouter_argument(Commande *cmd, const char *mot)
{
    /* +2 : la case du nouveau mot ET celle du NULL final.                  */
    if (cmd->argc + 2 > cmd->cap_argv) {
        cmd->cap_argv *= 2;
        cmd->argv = xrealloc(cmd->argv, cmd->cap_argv * sizeof(char *));
    }
    cmd->argv[cmd->argc] = xstrdup(mot);   /* notre PROPRE copie du mot     */
    cmd->argc++;
    cmd->argv[cmd->argc] = NULL;
}

/* Ajoute une redirection (type + nom de fichier) à la commande.           */
static void ajouter_redirection(Commande *cmd, TypeToken type,
                                const char *fichier)
{
    if (cmd->nb_redirs == cmd->cap_redirs) {
        cmd->cap_redirs = (cmd->cap_redirs == 0) ? 2 : cmd->cap_redirs * 2;
        cmd->redirs = xrealloc(cmd->redirs,
                               cmd->cap_redirs * sizeof(Redirection));
    }
    cmd->redirs[cmd->nb_redirs].type    = type;
    cmd->redirs[cmd->nb_redirs].fichier = xstrdup(fichier);
    cmd->nb_redirs++;
}

/* ============================================================================
 * PARTIE 2 : remplir un Pipeline
 * ========================================================================== */

/* Ajoute une nouvelle commande vide à la fin du pipeline et renvoie son
 * adresse : c'est elle que l'on remplit ensuite ("commande courante").    */
static Commande *nouvelle_commande(Pipeline *p)
{
    if (p->nb_commandes == p->cap_commandes) {
        p->cap_commandes = (p->cap_commandes == 0) ? 2 : p->cap_commandes * 2;
        p->commandes = xrealloc(p->commandes,
                                p->cap_commandes * sizeof(Commande));
    }
    initialiser_commande(&p->commandes[p->nb_commandes]);
    p->nb_commandes++;
    return &p->commandes[p->nb_commandes - 1];
}

/* Affiche un message d'erreur de syntaxe dans le style de bash.           */
static void erreur_syntaxe(const char *pres_de)
{
    fprintf(stderr, "ocsh: erreur de syntaxe près de '%s'\n", pres_de);
}

/* ============================================================================
 * PARTIE 3 : le parser
 * ----------------------------------------------------------------------------
 * On parcourt les tokens UNE seule fois, de gauche à droite, en remplissant
 * la "commande courante". Un -> termine la commande courante et en commence
 * une nouvelle.
 * ========================================================================== */
int parser(const ListeTokens *liste, Pipeline *p)
{
    Commande *cmd;    /* la commande que l'on est en train de remplir       */

    /* Pipeline vide au départ.                                             */
    p->commandes     = NULL;
    p->nb_commandes  = 0;
    p->cap_commandes = 0;
    p->arriere_plan  = 0;
    p->texte         = NULL;

    cmd = nouvelle_commande(p);   /* la première commande                   */

    for (int i = 0; i < liste->nb; i++) {
        const Token *t = &liste->tokens[i];

        switch (t->type) {

        /* ---- Un mot : il va dans argv de la commande courante ---------- */
        case TOK_MOT:
            ajouter_argument(cmd, t->texte);
            break;

        /* ---- <  >  >> : le token SUIVANT doit être un mot (le fichier) - */
        case TOK_REDIR_IN:
        case TOK_REDIR_OUT:
        case TOK_REDIR_APPEND:
            if (i + 1 >= liste->nb) {
                /* rien après : "say >"                                     */
                erreur_syntaxe("fin de ligne");
                goto erreur;
            }
            if (liste->tokens[i + 1].type != TOK_MOT) {
                /* un opérateur après : "say > ->"                          */
                erreur_syntaxe(nom_operateur(liste->tokens[i + 1].type));
                goto erreur;
            }
            ajouter_redirection(cmd, t->type, liste->tokens[i + 1].texte);
            i++;    /* on a "consommé" le nom du fichier : on le saute      */
            break;

        /* ---- -> : fin de la commande courante, début d'une nouvelle ---- */
        case TOK_PIPE:
            if (cmd->argc == 0) {
                /* rien avant le -> : "-> wc" ou "ls -> -> wc"              */
                erreur_syntaxe("->");
                goto erreur;
            }
            cmd = nouvelle_commande(p);
            break;

        /* ---- & : autorisé seulement à la toute fin --------------------- */
        case TOK_ARRIERE_PLAN:
            if (i != liste->nb - 1) {
                /* quelque chose après le & : "ls & wc"                     */
                erreur_syntaxe("&");
                goto erreur;
            }
            p->arriere_plan = 1;
            break;
        }
    }

    /* Vérification finale : la dernière commande doit avoir un mot.
     *   "ls ->"   : la commande après -> est vide
     *   "&"       : aucune commande avant &
     *   "> f.txt" : une redirection mais aucun mot                         */
    if (cmd->argc == 0) {
        if (p->nb_commandes > 1)
            erreur_syntaxe("->");
        else if (p->arriere_plan)
            erreur_syntaxe("&");
        else
            erreur_syntaxe("fin de ligne");
        goto erreur;
    }

    return 0;     /* syntaxe correcte                                       */

erreur:
    /* "goto erreur" saute ici : on libère tout ce qui a déjà été construit.
     * C'est l'un des rares usages propres de goto en C : un seul endroit
     * pour le nettoyage, au lieu de le répéter à chaque erreur.           */
    liberer_pipeline(p);
    return -1;
}

/* ============================================================================
 * PARTIE 4 : libérer et afficher
 * ========================================================================== */

/* Libère TOUT : chaque mot, chaque nom de fichier, puis les tableaux.     */
void liberer_pipeline(Pipeline *p)
{
    for (int c = 0; c < p->nb_commandes; c++) {
        Commande *cmd = &p->commandes[c];

        for (int i = 0; i < cmd->argc; i++)
            free(cmd->argv[i]);
        free(cmd->argv);

        for (int r = 0; r < cmd->nb_redirs; r++)
            free(cmd->redirs[r].fichier);
        free(cmd->redirs);
    }
    free(p->commandes);
    free(p->texte);

    p->commandes     = NULL;
    p->nb_commandes  = 0;
    p->cap_commandes = 0;
    p->texte         = NULL;
}

/* Affiche la structure, par exemple :
 *   Pipeline : 2 commande(s), arrière-plan : non
 *     [1] argv = {"show", "f.txt", NULL}
 *     [2] argv = {"wc", "-l", NULL}   redirections : > "out.txt"           */
void afficher_pipeline(const Pipeline *p)
{
    printf("Pipeline : %d commande(s), arrière-plan : %s\n",
           p->nb_commandes, p->arriere_plan ? "oui" : "non");

    for (int c = 0; c < p->nb_commandes; c++) {
        const Commande *cmd = &p->commandes[c];

        printf("  [%d] argv = {", c + 1);
        for (int i = 0; i < cmd->argc; i++)
            printf("\"%s\", ", cmd->argv[i]);
        printf("NULL}");

        if (cmd->nb_redirs > 0) {
            printf("   redirections :");
            for (int r = 0; r < cmd->nb_redirs; r++)
                printf(" %s \"%s\"", nom_operateur(cmd->redirs[r].type),
                       cmd->redirs[r].fichier);
        }
        printf("\n");
    }
    fflush(stdout);
}
