/* ============================================================================
 * utils.c  —  Petits outils mémoire partagés par tout le projet
 * ----------------------------------------------------------------------------
 * Responsable : Membre A
 *
 * Le préfixe "x" est une convention en C : xrealloc et xstrdup font la même
 * chose que realloc et strdup, mais ne renvoient JAMAIS NULL. Si la mémoire
 * manque (très rare), ils affichent une erreur et arrêtent ocsh.
 * Avantage : le reste du code n'a pas besoin de tester NULL après chaque
 * allocation, il est donc plus court et plus lisible.
 * ========================================================================== */

#include "ocsh.h"

/* realloc "sûr" : agrandit (ou crée, si ptr == NULL) une zone mémoire.     */
void *xrealloc(void *ptr, size_t taille)
{
    void *nouveau = realloc(ptr, taille);
    if (nouveau == NULL) {
        perror("ocsh: mémoire insuffisante");
        exit(1);
    }
    return nouveau;
}

/* strdup "sûr" : crée une copie du texte s (à libérer avec free).          */
char *xstrdup(const char *s)
{
    char *copie = strdup(s);
    if (copie == NULL) {
        perror("ocsh: mémoire insuffisante");
        exit(1);
    }
    return copie;
}
