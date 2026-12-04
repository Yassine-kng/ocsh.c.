/* ============================================================================
 * redirect.c  —  Les redirections  <  >  >>
 * ----------------------------------------------------------------------------
 * Responsable : Membre B          Jalon 2 : "redirections via dup2"
 *
 * Principe (leçon 5) : rediriger, c'est REBRANCHER une "prise" (descripteur
 * de fichier) avant que le programme ne s'exécute.
 *
 *   >   open(fichier, O_WRONLY | O_CREAT | O_TRUNC,  0644)  puis dup2(fd, 1)
 *   >>  open(fichier, O_WRONLY | O_CREAT | O_APPEND, 0644)  puis dup2(fd, 1)
 *   <   open(fichier, O_RDONLY)                             puis dup2(fd, 0)
 *
 * Qui appelle quoi :
 *   - Commande externe : appliquer_redirections() dans l'ENFANT, entre fork
 *     et exec. exec garde les descripteurs : le programme écrit dans le
 *     fichier sans le savoir, et le shell parent n'est jamais touché.
 *   - Builtin (say hello > f.txt) : il tourne DANS le shell, donc on fait
 *     sauvegarder_fds() -> appliquer_redirections() -> builtin ->
 *     restaurer_fds(), sinon tout l'affichage suivant d'ocsh irait dans
 *     le fichier.
 * ========================================================================== */

#include "ocsh.h"

/* Applique toutes les redirections de la commande, de gauche à droite.
 * Renvoie 0 si tout va bien, -1 en cas d'erreur (message déjà affiché).    */
int appliquer_redirections(const Commande *cmd)
{
    for (int i = 0; i < cmd->nb_redirs; i++) {
        const Redirection *r = &cmd->redirs[i];
        int options;   /* comment ouvrir le fichier                         */
        int cible;     /* quelle prise rebrancher : 0 (entrée) ou 1 (sortie) */
        int fd;

        switch (r->type) {
            case TOK_REDIR_IN:                       /*  <                  */
                options = O_RDONLY;
                cible   = STDIN_FILENO;              /*  = 0                */
                break;
            case TOK_REDIR_OUT:                      /*  >  (écrase)        */
                options = O_WRONLY | O_CREAT | O_TRUNC;
                cible   = STDOUT_FILENO;             /*  = 1                */
                break;
            case TOK_REDIR_APPEND:                   /*  >> (ajoute)        */
                options = O_WRONLY | O_CREAT | O_APPEND;
                cible   = STDOUT_FILENO;
                break;
            default:
                continue;
        }

        /* 1. OUVRIR le fichier. 0644 = droits rw-r--r-- si on le crée.
         *    open renvoie le plus petit numéro de prise libre (souvent 3). */
        fd = open(r->fichier, options, 0644);
        if (fd < 0) {
            /* ex. "ocsh: inexistant.txt: No such file or directory"        */
            fprintf(stderr, "ocsh: %s: %s\n", r->fichier, strerror(errno));
            return -1;
        }

        /* 2. REBRANCHER : la prise "cible" mène maintenant au fichier.     */
        if (dup2(fd, cible) < 0) {
            perror("ocsh: dup2");
            close(fd);
            return -1;
        }

        /* 3. FERMER le doublon : la prise "cible" suffit.                  */
        close(fd);
    }
    return 0;
}

/* Avant de rediriger un builtin : garder une copie de 0, 1 et 2.
 * dup(i) crée une nouvelle prise qui mène au même endroit que i.          */
void sauvegarder_fds(int sauvegarde[3])
{
    fflush(stdout);   /* vider le tampon AVANT : ce texte va à l'écran      */
    for (int i = 0; i < 3; i++)
        sauvegarde[i] = dup(i);
}

/* Après le builtin : remettre 0, 1 et 2 comme avant, et fermer les copies. */
void restaurer_fds(int sauvegarde[3])
{
    fflush(stdout);   /* vider le tampon AVANT : ce texte va au fichier     */
    for (int i = 0; i < 3; i++) {
        if (sauvegarde[i] >= 0) {
            dup2(sauvegarde[i], i);
            close(sauvegarde[i]);
        }
    }
}
