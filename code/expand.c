/* ============================================================================
 * expand.c  —  Expansion des variables et substitution de commande
 * ----------------------------------------------------------------------------
 * Responsable : Membre D          Jalons 4 et 5
 *
 * Le lexer (Membre A) appelle developper_special() chaque fois qu'il voit
 * un '$' ou un '`' en dehors des guillemets simples.
 *
 * CONTRAT (fixé dans ocsh.h) :
 *   p         : pointe sur le '$' ou le '`' dans la ligne
 *   resultat  : on y range le texte de remplacement (alloué avec malloc)
 *   renvoie   : le nombre de caractères de la ligne "mangés"
 *
 *   Forme        Exemple          Remplacé par                 Mangés
 *   $NOM         $HOME/doc        /home/ali                    5
 *   ${NOM}       ${USER}_x        ali                          7
 *   $?           $?               code de la dernière commande 2
 *   $!           $!               PID du dernier &             2
 *   $$           $$               PID d'ocsh                   2
 *   $(cmd)       $(path)          sortie de la commande        7
 *   `cmd`        `path`           sortie de la commande        6
 *   autre        $ seul, $5...    "$" (laissé tel quel)        1
 *
 * POURQUOI l'expansion est appelée PAR LE LEXER : il sait si on est dans
 * '...' (pas d'expansion) ou "..." (expansion). Et comme chaque ligne est
 * relue au moment de son exécution, les variables sont toujours à jour
 * (indispensable pour les boucles while de l'étape 6).
 * ========================================================================== */

#include "ocsh.h"

/* Un caractère qui peut faire partie d'un nom de variable ?               */
static int car_de_nom(char c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                    || (c >= '0' && c <= '9');
}

/* Copie d'un nombre sous forme de texte : 127 -> "127".                    */
static char *nombre_en_texte(long n)
{
    char tampon[32];
    snprintf(tampon, sizeof(tampon), "%ld", n);
    return xstrdup(tampon);
}

/* Trouve la parenthèse ')' qui ferme celle de p[0] == '('.
 * Compte la profondeur pour gérer $(a $(b) c) et saute les guillemets.
 * Renvoie la position de la ')' fermante, ou -1 si elle manque.            */
static int trouver_parenthese_fermante(const char *p)
{
    int  profondeur = 0;
    char guillemet  = 0;          /* 0, '\'' ou '"' selon où l'on est       */

    for (int i = 0; p[i] != '\0'; i++) {
        char c = p[i];
        if (guillemet) {                      /* dans des guillemets :      */
            if (c == guillemet)               /* on attend juste la fin     */
                guillemet = 0;
            continue;
        }
        if (c == '\'' || c == '"')
            guillemet = c;
        else if (c == '(')
            profondeur++;
        else if (c == ')') {
            profondeur--;
            if (profondeur == 0)
                return i;
        }
    }
    return -1;
}

/* ============================================================================
 * La fonction appelée par le lexer
 * ========================================================================== */
int developper_special(const char *p, char **resultat)
{
    /* ---- `commande` : ancienne syntaxe de la substitution ---------------- */
    if (p[0] == '`') {
        const char *fin = strchr(p + 1, '`');
        if (fin == NULL) {                    /* pas de ` fermant : texte    */
            *resultat = xstrdup("`");
            return 1;
        }
        char *commande = strndup(p + 1, fin - (p + 1));
        *resultat = substitution_commande(commande);
        free(commande);
        return (int)(fin - p) + 1;            /* tout, y compris les deux `  */
    }

    /* ---- À partir d'ici, p[0] vaut '$' ----------------------------------- */
    char c = p[1];

    if (c == '?') {                           /* $?  code de retour         */
        *resultat = nombre_en_texte(g_dernier_statut);
        return 2;
    }
    if (c == '!') {                           /* $!  PID du dernier &       */
        *resultat = (g_dernier_pid_ap > 0) ? nombre_en_texte(g_dernier_pid_ap)
                                           : xstrdup("");
        return 2;
    }
    if (c == '$') {                           /* $$  PID d'ocsh (bonus)     */
        *resultat = nombre_en_texte(getpid());
        return 2;
    }

    if (c == '(') {                           /* $(commande)                */
        int fin = trouver_parenthese_fermante(p + 1);
        if (fin < 0) {
            fprintf(stderr, "ocsh: erreur : $( sans ) fermante\n");
            *resultat = xstrdup("");
            return (int)strlen(p);            /* on abandonne la fin        */
        }
        char *commande = strndup(p + 2, fin - 1);  /* entre ( et )          */
        *resultat = substitution_commande(commande);
        free(commande);
        return fin + 2;                       /* '$' + "(...)"              */
    }

    if (c == '{') {                           /* ${NOM}                     */
        const char *fin = strchr(p + 2, '}');
        if (fin == NULL) {
            fprintf(stderr, "ocsh: ${ : bad substitution\n");
            *resultat = xstrdup("");
            return (int)strlen(p);
        }
        char *nom = strndup(p + 2, fin - (p + 2));
        if (!nom_variable_valide(nom)) {
            fprintf(stderr, "ocsh: ${%s}: bad substitution\n", nom);
            *resultat = xstrdup("");
        } else {
            const char *valeur = variable_lire(nom);
            *resultat = xstrdup(valeur ? valeur : "");   /* absente -> ""  */
        }
        free(nom);
        return (int)(fin - p) + 1;
    }

    if (c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
        /* $NOM : le nom s'arrête au premier caractère qui n'est ni lettre,
         * ni chiffre, ni '_'.   $HOME/doc -> nom = "HOME"                 */
        int longueur = 1;
        while (car_de_nom(p[1 + longueur]))
            longueur++;
        char *nom = strndup(p + 1, longueur);
        const char *valeur = variable_lire(nom);
        *resultat = xstrdup(valeur ? valeur : "");
        free(nom);
        return 1 + longueur;
    }

    /* $ seul, $ suivi d'un espace, d'un chiffre... : on garde le "$".      */
    *resultat = xstrdup("$");
    return 1;
}

/* ============================================================================
 * La substitution de commande $(...) (leçon 9)
 * ----------------------------------------------------------------------------
 * C'est un PIPE entre ocsh et un enfant, mais cette fois c'est le shell
 * lui-même qui lit le tuyau :
 *
 *   PARENT                                ENFANT (copie d'ocsh)
 *   pipe(tube) ; fork()  ───────────────► dup2(tube[1], 1) : sortie -> tuyau
 *   close(tube[1])  (sinon pas d'EOF)     executer_ligne(commande)
 *   lire tube[0] jusqu'à la fin ◄──────── écrit le résultat
 *   waitpid()  (APRÈS la lecture)         _exit(code)
 *   retirer les '\n' de la fin
 *
 * L'enfant peut comprendre "list -> wc -l" parce qu'il est une COPIE
 * d'ocsh : il a notre lexer, notre parser et notre moteur.
 * ========================================================================== */
char *substitution_commande(const char *commande)
{
    int   tube[2];
    pid_t pid;

    if (pipe(tube) < 0) {
        perror("ocsh: pipe");
        return xstrdup("");
    }

    fflush(stdout);     /* ne pas copier dans l'enfant du texte en attente  */
    bloquer_sigchld();  /* le gestionnaire ne doit pas voler cet enfant     */

    pid = fork();
    if (pid < 0) {
        perror("ocsh: fork");
        close(tube[0]);
        close(tube[1]);
        debloquer_sigchld();
        return xstrdup("");
    }

    if (pid == 0) {
        /* ===== ENFANT : exécute la commande, sa sortie va dans le tuyau == */
        signaux_enfant(0);
        close(tube[0]);
        dup2(tube[1], STDOUT_FILENO);
        close(tube[1]);

        char *copie = xstrdup(commande);
        int   code  = executer_ligne(copie);
        fflush(stdout);
        _exit(code);
    }

    /* ===== PARENT : lire tout ce que l'enfant écrit ======================= */
    close(tube[1]);     /* INDISPENSABLE : sinon read n'atteint jamais l'EOF */

    char   *texte    = NULL;
    size_t  longueur = 0;
    size_t  capacite = 0;
    char    morceau[4096];
    ssize_t lus;

    for (;;) {
        lus = read(tube[0], morceau, sizeof(morceau));
        if (lus < 0 && errno == EINTR)
            continue;                          /* interrompu : on relit     */
        if (lus <= 0)
            break;                             /* 0 = fin de fichier (EOF)  */
        if (longueur + lus + 1 > capacite) {
            capacite = (longueur + lus + 1) * 2;
            texte = xrealloc(texte, capacite);
        }
        memcpy(texte + longueur, morceau, lus);
        longueur += lus;
    }
    close(tube[0]);

    /* Attendre l'enfant APRÈS avoir tout lu (sinon interblocage si la
     * sortie remplit le tuyau, environ 64 Ko).                             */
    int statut;
    while (waitpid(pid, &statut, 0) < 0 && errno == EINTR)
        ;
    debloquer_sigchld();
    g_dernier_statut = decoder_statut(statut);

    if (texte == NULL)
        return xstrdup("");

    /* Retirer les retours à la ligne de la FIN (comme bash).               */
    while (longueur > 0 && texte[longueur - 1] == '\n')
        longueur--;
    texte[longueur] = '\0';
    return texte;
}
