# ocsh — Mini-shell en C

Projet 3 de **Systèmes d'Exploitation** (Pr. Ilias Tougui, UIR/ESIN).
Un interpréteur de commandes écrit en C qui appelle directement les appels système
du noyau : `fork`, `execvp`, `waitpid`, `pipe`, `dup2`, `open`, `sigaction`.

## Compilation et lancement (Linux / Ubuntu / WSL)

```bash
sudo apt install build-essential libreadline-dev   # readline est facultative (voir plus bas)
make                       # produit ./ocsh
./ocsh                     # mode interactif
./ocsh scripts/demo.ocsh   # mode script
make test                  # 49 tests automatiques
make clean
```

Si `libreadline-dev` est absente, `make` le détecte et compile **sans** readline
(ocsh fonctionne, mais sans flèches ni complétion par Tab). On peut aussi forcer :
`cd code && make READLINE=0`.

## Commandes

| Builtin | Équivalent | | Alias | Équivalent |
|---|---|---|---|---|
| `go [dossier]` | `cd` | | `list` | `ls` |
| `quit [code]` | `exit` | | `show` | `cat` |
| `path` | `pwd` | | `copy` | `cp` |
| `say [-n] texte` | `echo` | | `move` | `mv` |
| `info` | `help` | | `del` | `rm` |
| `past` | `history` | | `newdir` | `mkdir` |
| `osinfo` | affiche `Systèmes d'Exploitation -- UIR/ESIN` | | `newfile` | `touch` |
| `export NOM=val`, `jobs` | | | | |

Opérateurs : `cmd1 -> cmd2` (pipe), `>` `>>` `<` (redirections), `&` (arrière-plan).
Variables : `NOM=val`, `$NOM`, `${NOM}`, `$?`, `$!`, `$$`, `$(cmd)`, `` `cmd` ``.
Fichier de démarrage : `~/.ocshrc` (mode interactif). Historique : `~/.ocsh_history`.

## Démonstration

```
ocsh> list
ocsh> go ..
ocsh> path
ocsh> say hello > f.txt
ocsh> show f.txt
ocsh> show f.txt -> wc -l
ocsh> sleep 10 &
ocsh> ps
ocsh> osinfo
```

## Mode script (`ocsh script.ocsh`)

Chaque mot-clé (`then`, `else`, `fi`, `do`, `done`) est **seul sur sa ligne**.
La condition est une commande : code de retour 0 = vrai.

```
if test -f f.txt           for NOM in Ali Sara        I=1
then                       do                         while test $I -le 3
    say "existe"               say "Bonjour $NOM"     do
else                       done                           say "Tour $I"
    say "absent"                                          I=$(expr $I + 1)
fi                                                    done
```
Les blocs peuvent être imbriqués et aussi tapés au clavier (prompt `> `).
Un bloc mal fermé est signalé (code 2). `quit` arrête aussi un script.

## Organisation du code (`code/`)

| Fichier | Rôle | Membre |
|---|---|---|
| `ocsh.h` | structures et prototypes communs à tout le projet | A |
| `main.c` | point d'entrée : script ou interactif, variables globales | A |
| `repl.c` | boucle lire → exécuter, blocs multi-lignes au clavier | A |
| `lexer.c` | machine à états : mots, guillemets, `->` `>` `>>` `<` `&`, expansion | A |
| `parser.c` | tokens → `Pipeline` / `Commande`, erreurs de syntaxe | A |
| `executor.c` | `fork`, `pipe`, `dup2`, `execvp`, `waitpid`, codes de retour | A |
| `script.c` | `if` / `while` / `for` et exécution de scripts | A |
| `utils.c` | `xrealloc`, `xstrdup` | A |
| `builtins.c`, `redirect.c` | builtins, alias, redirections | B |
| `history.c` | historique, readline, complétion | B |
| `signals.c`, `jobs.c` | `SIGINT`, `SIGCHLD`, tâches en arrière-plan | C |
| `expand.c`, `variables.c` | `$VAR`, `$(...)`, variables, `.ocshrc` | D |

Trajet d'une ligne : `lexer` → `parser` → `executer_pipeline` → (builtin seul : dans le shell ;
sinon `fork` + `execvp` + `waitpid`, avec `pipe`/`dup2` entre les commandes).

## Choix de conception

- **`go` et `quit` sont des builtins exécutés dans le shell** : un processus fils ne peut pas
  changer le dossier ni arrêter son père.
- **Pipe** : N commandes = N processus reliés par N-1 tubes ; chaque processus ferme les bouts
  inutiles, sinon le lecteur ne voit jamais la fin de fichier.
- **`SIGCHLD` est bloqué** pendant un `fork`/`waitpid` pour que le gestionnaire ne vole pas le
  code de retour d'un fils ; il récolte les tâches `&` (aucun zombie).
- **Ctrl+C** tue la commande au premier plan (`$?` = 130) mais pas le shell ; les tâches `&` l'ignorent.
- Le résultat de `$(...)`, `` `...` `` et `$VAR` hors guillemets est découpé en mots (comme Bash) ;
  entre guillemets il reste un seul mot.

## Limites connues

- `fg` et `bg` ne sont pas implémentés (optionnels dans le sujet) ; `jobs` liste les tâches `&`.
- Ctrl+Z est ignoré (pas de suspension de processus).
- `A=1 commande` (variable temporaire pour une commande) est refusé.
- Pas de globbing (`*`), ni de `&&` / `||` / `;`, ni de `break` / `continue`.
- Syntaxe de script multi-lignes uniquement (pas de `if ...; then` sur une ligne).

## Tests

`make test` lance `tests/run_tests.sh` : démonstration du sujet, redirections, pipes, variables,
erreurs de syntaxe, `quit`, mode script, entrée non interactive et signaux (Ctrl+C, Ctrl+Z) avec
un pseudo-terminal. Le code a aussi été vérifié avec `-fsanitize=address,undefined` (aucune erreur).
