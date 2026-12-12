#!/usr/bin/env python3
"""check_sdk_api.py - compare chaque fonction vm_* implémentée dans src/mrert.c et src/mrefs.c avec son prototype dans
le SDK officiel (MRE-sdk/sdkinc, sdkextinc, commoninc).

Pourquoi : une appli MRE appelle la fonction avec les arguments du SDK. Si notre version attend un autre nombre
d'arguments, ou un entier là où le SDK donne un pointeur (et inversement), elle lit/écrit n'importe où (r1 non initialisé...)
ou renvoie une valeur que l'appli prend pour un pointeur. Les fonctions non faites étaient des stubs qui renvoient 0 :
une fonction « faite » avec une mauvaise signature est PIRE qu'un stub.

Contrôles (ABI ARM : tout tient dans r0-r3, donc seuls le nombre et la nature entier/pointeur comptent) :
  - nombre d'arguments ;
  - nature de chaque argument (pointeur ou entier) ;
  - nature du retour (void, pointeur, entier) ;
  - nom absent du SDK (fonction inventée) : simple avertissement.
Code de sortie : nombre d'erreurs (0 = conforme).
"""
import glob
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SDK_DIRS = ["MRE-sdk/sdkinc", "MRE-sdk/sdkextinc", "MRE-sdk/commoninc"]
IMPL_FILES = ["src/mrert.c", "src/mrefs.c", "src/mreext.c"]

# noms de types du SDK qui sont des pointeurs ou des fonctions de rappel
PTR_TYPES = {
    "VMWSTR", "VMSTR", "VM_TIMERPROC_T", "vm_key_handler_t", "vm_pen_handler_t", "vm_file_copy_cb",
    "VMUINT8*", "VMBYTE*",
}
# noms tolérés hors SDK : orthographes anciennes que des applis réelles demandent encore
KNOWN_EXTRA = {"vm_get_removeable_driver"}
PTR_NAME_RE = re.compile(r"(_cb|_callback|_handler_t|_proc_t|PROC_T|_cb_t)$", re.I)


def strip_comments(t):
    t = re.sub(r"/\*.*?\*/", " ", t, flags=re.S)
    return re.sub(r"//[^\n]*", " ", t)


def split_args(s):
    """sépare les arguments au niveau 0 des parenthèses"""
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    if len(out) == 1 and out[0] in ("void", ""):
        return []
    return out


def arg_class(a):
    a = re.sub(r"\bconst\b", " ", a)
    a = re.sub(r"\s+", " ", a).strip()
    if "(*" in a or "*" in a:
        return "ptr"
    words = re.findall(r"[A-Za-z_]\w*", a)
    if not words:
        return "int"
    # « VMWSTR name » : le type est le premier mot (le dernier mot est le nom du paramètre quand il y en a deux)
    typ = words[0] if len(words) == 1 else words[-2] if words[0] in ("unsigned", "signed", "struct") and len(words) > 2 else words[0]
    if typ in PTR_TYPES or PTR_NAME_RE.search(typ):
        return "ptr"
    return "int"


def ret_class(r):
    r = re.sub(r"\b(static|extern|const|inline)\b", " ", r)
    r = re.sub(r"\s+", " ", r).strip()
    if r == "void":
        return "void"
    if "*" in r or r in PTR_TYPES:
        return "ptr"
    return "int"


def load_sdk():
    txt = ""
    for d in SDK_DIRS:
        for f in sorted(glob.glob(os.path.join(ROOT, d, "*.h"))):
            txt += strip_comments(open(f, errors="replace").read()) + "\n"
    protos = {}
    # « type [*] nom ( args ) ; » — on exige un type avant le nom pour ne pas prendre les appels
    rx = re.compile(r"(?:^|[;}\n])\s*(?:extern\s+)?([A-Za-z_][\w \t\*]*?)\s*\b(vm_\w+)\s*\(([^;{}]*?)\)\s*;", re.S)
    for m in rx.finditer(txt):
        ret, name, args = m.group(1), m.group(2), m.group(3)
        if name in protos:
            continue
        protos[name] = (ret_class(ret), [arg_class(a) for a in split_args(args)])
    return protos


def load_impl():
    defs, alias = {}, {}
    for f in IMPL_FILES:
        t = strip_comments(open(os.path.join(ROOT, f)).read())
        # définitions « static type nom(args) { »
        for m in re.finditer(r"^\s*static\s+([A-Za-z_][\w \t\*]*?)\s*\b(\w+)\s*\(([^;{}]*?)\)\s*\{", t, re.M | re.S):
            defs[m.group(2)] = (ret_class(m.group(1)), [arg_class(a) for a in split_args(m.group(3))], f)
        # alias de la table : { "nom_sdk", (void *)fonction }
        for m in re.finditer(r'\{\s*"(\w+)"\s*,\s*\(void\s*\*\)\s*(\w+)\s*\}', t):
            alias[m.group(1)] = m.group(2)
    return defs, alias


def table_names():
    names = []
    for f in IMPL_FILES:
        t = strip_comments(open(os.path.join(ROOT, f)).read())
        names += re.findall(r"\bA\((\w+)\)", t)
        names += re.findall(r'\{\s*"(\w+)"\s*,\s*\(void\s*\*\)', t)
    return sorted(set(names))


def main():
    protos = load_sdk()
    defs, alias = load_impl()
    errors = warnings = 0
    for name in table_names():
        impl_name = alias.get(name, name)
        if impl_name not in defs:
            continue            # fonction fournie ailleurs (ex. libc de l'appli : srand, rand)
        ret, args, f = defs[impl_name]
        if name not in protos:
            if name.startswith("vm_") and name not in KNOWN_EXTRA:
                print("AVERT  %-34s absent du SDK officiel (inventé ?) [%s]" % (name, f))
                warnings += 1
            continue
        sret, sargs = protos[name]
        problems, notes = [], []
        shared = min(len(args), len(sargs))
        if len(args) > len(sargs):
            problems.append("%d argument(s) au lieu de %d (lit des registres non initialisés)" % (len(args), len(sargs)))
        elif len(args) < len(sargs):
            notes.append("ignore %d argument(s) (inoffensif pour un stub)" % (len(sargs) - len(args)))
        for i in range(shared):
            if args[i] != sargs[i]:
                problems.append("arg %d : %s au lieu de %s" % (i + 1, args[i], sargs[i]))
        if ret != sret and not (ret == "int" and sret == "void"):
            problems.append("retour %s au lieu de %s" % (ret, sret))
        if problems:
            print("ERREUR %-34s %s [%s]" % (name, "; ".join(problems), f))
            errors += 1
        elif notes:
            print("note   %-34s %s" % (name, "; ".join(notes)))
    print("-- %d erreur(s), %d avertissement(s), %d prototypes SDK lus" % (errors, warnings, len(protos)))
    return errors


if __name__ == "__main__":
    sys.exit(1 if main() else 0)
