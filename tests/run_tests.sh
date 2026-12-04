#!/usr/bin/env bash
# Tests automatiques d'ocsh.  Usage : make test   (ou bash tests/run_tests.sh)
# Chaque test lance ./ocsh dans un dossier temporaire avec un HOME vide, pour
# ne jamais toucher a ~/.ocshrc ni a ~/.ocsh_history de l'utilisateur.
cd "$(dirname "$0")/.." || exit 1
ROOT=$PWD
OCSH="$ROOT/ocsh"
[[ -x "$OCSH" ]] || { echo "ocsh absent : lancez d'abord 'make'"; exit 1; }
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
HOME=$(mktemp -d); export HOME; trap 'rm -rf "$TMP" "$HOME"' EXIT   # HOME separe du dossier de test
cd "$TMP" || exit 1
PASS=0; FAILN=0
ok()   { PASS=$((PASS+1)); }
fail() { FAILN=$((FAILN+1)); echo "ECHEC: $1"; [[ -n "$2" ]] && printf '   obtenu : <%s>\n' "$2"; }
# eq NOM ATTENDU OBTENU
eq()   { if [[ "$2" == "$3" ]]; then ok; else fail "$1" "$3"; echo "   attendu: <$2>"; fi; }
run()  { printf '%b' "$1" | "$OCSH" 2>&1; }          # session via un pipe
code() { printf '%b' "$1" | "$OCSH" >/dev/null 2>&1; echo $?; }

echo "== Demo officielle du sujet"
mkdir -p dir1
eq "demo 1 (go/path/say>/show)" "$TMP/dir1
$TMP
hello" "$(run "go dir1\npath\ngo ..\npath\nsay hello > f.txt\nshow f.txt\nquit\n")"
eq "list (alias ls)" "dir1
f.txt" "$(run 'list\n')"
eq "pipe ->" "1" "$(run 'show f.txt -> wc -l\n' | tr -d ' ')"
eq "osinfo" "Systèmes d'Exploitation -- UIR/ESIN" "$(run 'osinfo\n')"
out=$(run 'sleep 2 &\nps\n'); [[ "$out" == *"sleep"* ]] && ok || fail "sleep & puis ps" "$out"

echo "== Redirections, pipes, codes de retour"
run 'say un > a\nsay deux >> a\n' >/dev/null
eq "> puis >>" "un
deux" "$(cat a)"
eq "<" "2" "$(run 'wc -l < a\n' | tr -d ' ')"
eq "pipe 3 etages" "2" "$(run 'printf "a\\nb\\nc\\n" -> grep -v b -> wc -l\n' | tr -d ' ')"
eq "builtin dans un pipe" "3" "$(run 'say a b c -> wc -w\n' | tr -d ' ')"
eq "\$? apres false" "1" "$(run 'false\nsay $?\n')"
eq "commande inconnue = 127" "127" "$(code 'commande_xyz_inconnue\n')"
eq "dernier code du pipeline" "1" "$(code 'true -> false\n')"
eq "go dans le pere" "$TMP/dir1" "$(run 'go dir1\npath\n')"
eq "stdout restaure apres say >" "y" "$(run 'say x > g\nsay y\n')"

echo "== Variables et expansion"
eq "\$VAR et \${VAR}" "5 5y" "$(run 'X=5\nsay $X ${X}y\n')"
eq "quotes simples" '$HOME' "$(run "say '\$HOME'\n")"
eq "export visible dans un enfant" "[7]" "$(run 'export Y=7\nsh -c "echo [\\$Y]"\n')"
out=$(run 'sleep 0 &\nsay $!\n'); [[ "$out" =~ ^[0-9]+$ ]] && ok || fail "\$! numerique" "$out"
eq "\$(...)" "hi" "$(run 'say $(say hi)\n')"
eq "backticks" "yo" "$(run 'say `say yo`\n')"
eq "\$(...) coupe en 2 mots (comme bash)" "2" "$(run 'printf "%s\\n" $(say a b) -> wc -l\n' | tr -d ' ')"
eq "\"\$(...)\" reste 1 mot" "1" "$(run 'printf "%s\\n" "$(say a b)" -> wc -l\n' | tr -d ' ')"
eq "affectation A=\$(...) non coupee" "a b" "$(run 'A=$(say a b)\nsay "$A"\n')"
mkdir -p d2; : > "d2/a b"; : > d2/c
eq "list \$(say d2) puis args" "a b
c" "$(run 'list d2\n')"

echo "== Erreurs de syntaxe (code 2, rien d'execute)"
for l in 'say "abc' '-> ls' 'ls ->' 'say >' 'ls -> -> wc' 'ls & wc'; do
  eq "syntaxe: $l" "2" "$(code "$l\n")"
done

echo "== quit"
eq "quit 5" "5" "$(code 'quit 5\nsay non\n')"
eq "quit abc -> 2" "2" "$(code 'quit abc\n')"
eq "quit 300 -> 44 (mod 256)" "44" "$(code 'quit 300\n')"
eq "say -n" "ab" "$(run 'say -n a\nsay b\n' | tr -d '\n')"
eq "fi isole -> erreur" "2" "$(code 'fi\n')"

echo "== Mode script"
S="$ROOT/scripts"
cp "$S/demo.ocsh" "$S/tests_blocs.ocsh" . 
eq "demo.ocsh" "=== Début du script ===
test.txt existe
Bonjour Ali
Bonjour Sara
Bonjour Youssef
Tour 1
Tour 2
Tour 3
=== Fin, dernier code : 0 ===" "$("$OCSH" demo.ocsh)"
eq "tests_blocs.ocsh" "N = 1
deux !
N = 3
Fichier : a.txt
Fichier : b.txt
A1
A2
B1
B2
le pipe a trouvé 'jour'
apres if faux sans else : 0
fin" "$("$OCSH" tests_blocs.ocsh)"
printf 'for x in "a b" c\ndo\nsay [$x]\ndone\n' > s1.ocsh
eq "for: mot entre guillemets = 1 tour" "[a b]
[c]" "$("$OCSH" s1.ocsh)"
printf 'for f in $(list d2)\ndo\nsay [$f]\ndone\n' > s2.ocsh
eq "for sur \$(list)" "[a]
[b]
[c]" "$("$OCSH" s2.ocsh)"
printf 'if true\nthen\nsay NOPE\n' > s3.ocsh
out=$("$OCSH" s3.ocsh 2>&1); c=$?
[[ $c == 2 && "$out" == *"sans 'fi'"* && "$out" != *NOPE* ]] && ok || fail "if sans fi" "$out"
printf 'say avant\nquit 4\nsay apres\n' > s4.ocsh
out=$("$OCSH" s4.ocsh); c=$?; eq "quit dans un script" "avant|4" "$out|$c"
printf 'for i in 1 2 3\ndo\nsay $i\nquit\ndone\n' > s5.ocsh
eq "quit dans un for" "1" "$("$OCSH" s5.ocsh)"
{ for i in $(seq 40); do echo "true &"; done; echo "say fin"; } > s6.ocsh
eq "40 '&' dans un script: pas de message" "fin" "$("$OCSH" s6.ocsh 2>&1)"
out=$("$OCSH" absent.ocsh 2>&1); c=$?; [[ $c == 127 ]] && ok || fail "script absent" "$c $out"

echo "== Entree non interactive : pas de prompt ni d'echo"
eq "pas de prompt dans un pipe" "hi" "$(printf 'say hi\n' | "$OCSH")"

echo "== Signaux (terminal reel simule avec pty)"
if command -v python3 >/dev/null; then
  cat > ptyrun.py <<'PY'
import pty, os, sys, time, select
def session(cmds, delay=0.7):
    pid, fd = pty.fork()
    if pid == 0:
        os.execv(sys.argv[1], [sys.argv[1]])
    out = b''
    def rd(t):
        nonlocal out
        end = time.time() + t
        while time.time() < end:
            r, _, _ = select.select([fd], [], [], 0.1)
            if r:
                try: d = os.read(fd, 4096)
                except OSError: return
                if not d: return
                out += d
    rd(1.0)
    for c in cmds:
        if c == 'WAIT': time.sleep(1.2); os.write(fd, b'\n')
        else: os.write(fd, {'^C': b'\x03', '^Z': b'\x1a'}.get(c, c.encode() + b'\n'))
        rd(delay)
    os.write(fd, b'\x04'); rd(0.5)
    return out.decode(errors='replace')
which = sys.argv[2]
t = time.time()
if which == 'ctrlc':   o = session(['sleep 10', '^C', 'say code=$?'])
if which == 'prompt':  o = session(['^C', 'say vivant'])
if which == 'bg':      o = session(['sleep 1 &', 'WAIT', 'say fin'], 0.8)
if which == 'ctrlz':   o = session(['sleep 2', '^Z', 'say apres'], 0.5)
print(o.replace('\r', ''))
print('DUREE=%.1f' % (time.time() - t))
PY
  o=$(python3 ptyrun.py "$OCSH" ctrlc);  [[ "$o" == *"code=130"* || "$o" == *"130"* ]] && ok || fail "Ctrl+C tue la commande, \$?=130" "$o"
  o=$(python3 ptyrun.py "$OCSH" prompt); [[ "$o" == *"vivant"* ]] && ok || fail "Ctrl+C au prompt: le shell survit" "$o"
  o=$(python3 ptyrun.py "$OCSH" bg);  [[ "$o" =~ \[1\]\ [0-9]+ && "$o" == *"Done"* ]] && ok || fail "interactif: [1] pid puis Done" "$o"
  o=$(python3 ptyrun.py "$OCSH" ctrlz);  [[ "$o" == *"apres"* ]] && ok || fail "Ctrl+Z ne bloque pas le shell" "$o"
else
  echo "   (python3 absent : tests de signaux ignores)"
fi

echo
if [[ $FAILN -eq 0 ]]; then echo "RESULTAT : $PASS tests reussis, 0 echec"; exit 0
else echo "RESULTAT : $PASS reussis, $FAILN ECHEC(S)"; exit 1; fi
