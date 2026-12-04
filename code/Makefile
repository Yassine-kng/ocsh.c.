# =============================================================================
# Makefile d'ocsh  —  Responsable : Membre A
# -----------------------------------------------------------------------------
# Usage :
#   make             compile tout et produit l'exécutable ./ocsh
#   make READLINE=0  compile SANS readline (si libreadline-dev manque)
#   make clean       supprime les fichiers objets (.o)
#   make fclean      supprime les .o ET l'exécutable
#   make re          recompile tout depuis zéro
#
# readline s'installe avec :   sudo apt install libreadline-dev
#
# ATTENTION : les lignes de commande sous une règle commencent par une
# TABULATION, pas par des espaces (sinon : "missing separator").
# =============================================================================

# Le compilateur C
CC      = gcc

# Options de compilation :
#   -Wall -Wextra   afficher le maximum d'avertissements (aide à trouver les bugs)
#   -g              garder les infos de débogage (pour gdb / valgrind)
#   -D_GNU_SOURCE   activer getline, setenv, sigaction... dans les en-têtes
CFLAGS  = -Wall -Wextra -g -D_GNU_SOURCE

# Bibliothèques à lier
LDLIBS  =

# readline (flèches, historique, Tab) : détectée AUTOMATIQUEMENT.
#   - si <readline/readline.h> est installé : READLINE=1
#   - sinon : READLINE=0 (ocsh marche, mais sans flèches ni Tab)
#   On peut forcer : "make READLINE=0"  ou  "make READLINE=1".
#   Installer readline :   sudo apt install libreadline-dev
READLINE ?= $(shell printf '\043include <readline/readline.h>\n' | $(CC) -E -x c - >/dev/null 2>&1 && echo 1 || echo 0)
ifeq ($(READLINE),1)
CFLAGS  += -DOCSH_READLINE
LDLIBS  += -lreadline
else
$(warning readline introuvable : compilation SANS readline (sudo apt install libreadline-dev pour l'activer))
endif

# Nom de l'exécutable produit
NAME    = ocsh

# Liste des fichiers sources. Chaque membre AJOUTE son fichier ici.
# Le "\" en fin de ligne veut dire "la liste continue à la ligne suivante".
#   ligne 1 : Membre A    ligne 2 : Membre B    ligne 3 : Membre C
#   ligne 4 : Membre D
SRC     = main.c repl.c utils.c lexer.c parser.c executor.c script.c \
          builtins.c redirect.c history.c \
          signals.c jobs.c \
          expand.c variables.c

# Les fichiers objets : même liste, avec .o au lieu de .c
OBJ     = $(SRC:.c=.o)

# ---- Règles -----------------------------------------------------------------

# Règle par défaut (la première) : construire l'exécutable
all: $(NAME)

# Édition de liens : assembler tous les .o en un seul programme
$(NAME): $(OBJ)
	$(CC) $(CFLAGS) -o $(NAME) $(OBJ) $(LDLIBS)

# Compilation : chaque fichier.c donne fichier.o
# ($< = le .c, $@ = le .o). On recompile aussi si ocsh.h a changé.
%.o: %.c ocsh.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJ)

fclean: clean
	rm -f $(NAME)

re: fclean all

# Ces noms sont des actions, pas des fichiers
.PHONY: all clean fclean re
