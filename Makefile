# Makefile racine : delegue a code/Makefile et place l'executable ./ocsh a la racine.
#   make        compile et cree ./ocsh
#   make test   lance tests/run_tests.sh
#   make clean  nettoie
all:
	$(MAKE) -C code
	cp code/ocsh ./ocsh

test: all
	bash tests/run_tests.sh

clean:
	$(MAKE) -C code fclean
	rm -f ocsh

.PHONY: all test clean
