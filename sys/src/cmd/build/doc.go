/*
Copyright 2018 Harvey OS Team
Copyright 2026 The build tool port for 9front

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/*
BUILDFILE FORMAT

A buildfile is a json object containing build objects. By convention, it's
broken out onto multiple lines indented by tabs, and the keys are TitleCased.

The environment variables PLAN9 (HARVEY is honoured as a fallback) and ARCH
are guaranteed to be set for the buildfile.

From ARCH the tool sets, unless they are in the environment already,
objtype (9front's name for it), O (the object letter), SUFFIX (of the
generated per-arch manifests, none for amd64), CONF (the kernel
configuration: pc, pc64, qemu), TOOLPREFIX (arm64: aarch64-linux-musl-)
and CPUS (the processors: the source files of a manifest are compiled
CPUS at a time, each by a compiler run of its own; CPUS=1 one after the
other). PLAN9 defaults to the git checkout, on Plan 9 without one to /
(the installed system's tree); on Plan 9 CC defaults to gcc and ARCH to
$objtype, and the tools (ar, ld, nm, ...) are
the native toolchain's, before $path: gcc's binutils in /$cputype/gnu/bin
(9front's own ar and nm take other options), with CC=clang LLVM's
(llvm-ar, ld.lld, llvm-nm, ...) in /$cputype/clang/bin. With CC=clang the tools
have LLVM's names on Linux too, and TOOLPREFIX does not apply. AR, LD, NM,
RANLIB, STRIP and OBJCOPY in the environment win, so that there
`cd /sys/src; build` builds the installed system. Without an argument the tool builds
build.json of the current directory, else the tree's
sys/src/build/build.json, which builds everything for ARCH
(sys/src/build/build.$ARCH.json, sys/src/build/gen/genbuild.py):

	CC=gcc ARCH=amd64 sys/src/cmd/build/build.exe

Any key that takes a path or array of paths as its value has absolute paths
re-rooted to the plan9 tree and variables in the string expanded once; so
are the words of the Pre and Post steps, which name the tree's steps by
absolute paths (bash /sys/src/build/step/X.sh) whatever directory the
manifest is in.

The shell commands in the "Pre" and "Post" steps must be in the subset of
syntax that's accepted by both POSIX sh and rc. Practically, this means
arguments with a "=" must be single-quoted, "test" must be called as
"test" (not "["), "if" statements may not have an "else" clause, "switch"
statements may not be used, "for" statements may only have one body command,
and redirection to a file descriptor cannont be used.

BUILD OBJECT

A build object has the following keys and types:

	Projects        []string
	Pre             []string
	Post            []string
	Cflags          []string
	Oflags          []string
	Include         []string
	SourceFiles     []string
	ObjectFiles     []string
	Libs            []string
	Env             []string
	SourceFilesCmd  []string
	Program         string
	Library         string
	Install         string
	Ape             bool
	IncludePath     []string
	Compat          bool
	Noinc           bool
	Append          bool
	Shared          bool
	Whole           bool
	Objtag          string
	Clean           []string
	Kernel          kernel

These are the steps taken, in order:

	Env
	Include
	Projects
	Pre
	Kernel
	[compile] SourceFiles SourceFilesCmd Cflags Program
	[link] ObjectFiles Libs Oflags Library
	Install
	Post

"[compile]" and "[link]" are steps synthesized from the specified keys.

The meaning of the keys is as follows:

"Env" is an array of environment variables to be put in the environment of
every command run in a build. They are expanded once and only available for
use in other steps.

"Include" is an array of buildfiles to "merge" into the current one. This
is done before other projects are built.

"Projects" is an array of buildfiles to build in their entirety before
starting the current build.

"Pre" is an array of commands to run before starting the build.

"Kernel" is a kernel build object. See the kernel object section.

"Cflags" is an array of flags to pass to the C compiler. They are in addition
to the standard flags of

	-std=c11 -c -I /$ARCH/include -I /sys/include -I .

The standard include paths are re-rooted to the plan9 tree if not on a plan9
system.

"CflagsTime" names macros the tool defines as the time it started, in seconds
since the epoch: -DNAME=seconds, where a mkfile's recipe has
-DNAME=`{date -n} (cwfs' DATE). No shell runs; the flag is no part of a
compile's signature (-D does not compile again for it).

"Asflags" is an array of flags for the assembly files (.s/.S) only, after
the -m flags they take from Cflags: a mkfile's AFLAGS (riscv64's kernels:
-DPHYSDRAM of the CONF's #physdram, which l.S's boot page table needs as
much as the C code; Cflags' -D flags do not reach the assembly, see
"Compat").

"SourceFilesCmd" is an array of C files where each one should result in an
executable. If this key is provided, "SourceFiles" and "Program" are ignored.

"SourceFiles" is an array of C files that will ultimately produce a single
binary or library, named by "Program" or "Library" respectively.

"Ape" compiles the sources the way pcc does for the ANSI/POSIX
environment: the include path is /$ARCH/include/ape, /sys/include/ape
and . instead of /$ARCH/include, /sys/include and .

"IncludePath" replaces the standard include path (that of "Ape" too):
sources with headers of their own (musl's, in APE). The directories are
relative to the buildfile's directory; absolute ones are re-rooted as the
standard ones.

"Compat" compiles with the plan9 gcc's own include path first
(../9front-gcc: the POSIX compatibility headers, pthreads, C11 threads,
C99 math, then APE) and the tree's /$ARCH/include/ape and
/sys/include/ape after it (-idirafter), for code that needs the
compatibility layer, such as Mesa (sys/src/mesa). With -I the tree's
APE headers would come first where they are not the compiler's own
directories, as on 9front building a copy of the tree. Its assembly files
(.S) get the -I, -D and -U flags of Cflags too (libffi's include
fficonfig.h); other manifests' assembly only the include structure.

"Noinc" leaves out the standard include path (/$ARCH/include,
/sys/include and .): the build object brings its own in Cflags, as the
Linux drivers do with the LinuxKPI's headers (sys/src/linux).

"Append" adds the objects to an existing "Library" archive, replacing
members of the same name, instead of creating the archive anew. It
builds one archive from several directories the way mk's ar does
(APE's libap). An "Append" part with an "Objtag" first removes the
members with its tag that no "Append" part of its manifest file (to the
same "Library", with the same tag) builds any more: a source dropped
from the manifest would otherwise stay in the archive with -D, as the
base part archives anew only when its own objects change. So one tag of
an archive belongs to one manifest file. It is done only when the whole
manifest file is built: with some of its parts chosen by name, the
others' members would look dropped.

"Shared" marks the manifest that starts such an archive (libap's gen):
other manifests "Append" to its "Library", so -D does not expect the
archive to hold this manifest's objects only.

"Whole" makes the "Library" one relocatable object of all its objects
(ld -r), archived as its only member libx.o: a program that links any
of it gets all of it, as with meson's link_whole; its hidden symbols
become local (objcopy --localize-hidden), as a shared library keeps
them. Mesa's driver tables
refer to their entry points weakly, and a weak reference takes no
member out of an archive (sys/src/mesa/build.json).  The object's list of
objects is kept beside it (libx.o.objs): -D makes it again when the
manifest's list changed, even if no object is newer than the archive.

"Objtag" names the objects x.<Objtag>.o instead of x.o. The kernel's
libraries (klib.json, "k") compile the userspace libraries' sources in
the same directory with other flags; with their own names both sets of
objects stay, and -D finds each up to date.

"Program" is the name of the final executable for the files specified by
"SourceFiles".

"Oflags" is an array of flags to pass to the linker. They are in addition
to the standard flags of

	-o $program $objfiles -L /$ARCH/lib.gcc $libs

The lib path is re-rooted to the plan9 tree if not on a plan9 system.

"ObjectFiles" is an array of strings specifying object files to be linked
into the final program specified by "Program". Any object files produced
by the preceeding "[compile]" step are automatically added to this before
beginning the "[link]" step.

"Libs" is a an array of library arguments to pass to the linker.

"Library" is the name of the archive resulting from bundling "SourceFiles"
into a library. The resulting archive has 'ranlib' run on it automatically.

"Install" is a directory where the result of the "[link]" step is moved
to. If it does not exist, it is created.

"Post" is an array of commands to run last during the build.

"Clean" is an array of files (globs, relative to the buildfile's
directory) that the "Pre" commands generate. With -clean the build tool
removes them together with what it makes there itself -- objects, links
not yet installed, archives installed into a source directory, a kernel's
generated C file and headers, the targets of "Pre" cp and mv commands --
and builds nothing, like mk clean. Installed targets stay.

The steps get BUILDTOOL, the path of the tool running them (build.exe in a
checkout, /$cputype/bin/build on an installed 9space), for those that run
it again (an rc step's build -D of another tree, -elf2aout).

With -flags the build tool builds nothing and runs no step: it prints
what it would compile and link the first entry the arguments select with,
as rc assignments -- TOOLSET, CCRT, the tools CC, LD, AR, NM, OBJCOPY,
RANLIB and STRIP as it found them, and the entry's merged flags: cflags
("Cflags"; the tool puts -std=c11 and the include path before them),
asflags (what an assembly source gets), ldflags ("Oflags"), libs
("Libs") and kernel (the entry's name for a kernel, else empty). ccmk(1)
runs 9front's mkfiles with them:

	CC=clang build -flags /sys/src/9/pc64/build.json '^pc64$'

DEPENDENCIES (-D)

Every compile writes, beside x.o, gcc's dependency file x.d (-MD: the
source and every header it read, the compiler's system headers too) with a signature of the compile command.
With -D the build tool does only what is out of date, as mk does: it
compiles a source whose object is missing, of another $ARCH, made by
another command, or older than the source, one of its headers or the
compiler (CC's binary, for gcc also the cc1 and as it runs: a rebuilt
compiler of the same name compiles everything again);
archives a library again (from all its objects) when one of them is
newer than the archive; links a program again when one of its objects
or libraries, the linker (LD) or a linker script (-T in "Oflags") is
newer, or the link differs from the last one (its objects, "Libs" and
"Oflags": x.lsig beside the program); and each command of "SourceFilesCmd" by its
object and installed program; an archive also when its members are
not its objects (an "Append" part: when its own are missing, after the
base part made the archive anew). "Pre" and "Post" commands always run;
a file named by "Clean" (or a "Pre" cp/mv target) that they write again
with the same content keeps its time, as do a kernel's generated C file
(but for its kerndate) and headers.

KERNEL OBJECT

A build object has the following keys and types:

	Systab   string
	ConfFile string
	Ramfiles map[string]string
	Config   kernconfig

kernconfig:

	Code []string  // the "port" section: arbitrary C
	Dev  []string  // the "dev" section
	Link []string  // the "link" section
	Ip   []string  // the "ip" section
	Misc []string  // the "misc" section

Every element of Code, Dev, Link, Ip and Misc is one line of the
corresponding section of a 9front kernel CONF file, e.g. "pnp	pci"
or "vgasoft	=cur	swcursor".  This preserves the mkdevc(8) and
mkdevlist(8) semantics exactly.  "Systab" is the header defining the
syscall numbers, used to generate ../port/systab.h; errstr.h is derived
from ../port/error.h relative to the kernel build directory.

"ConfFile" is the CONF file whose contents end up in the kernel as
configfile[] (shown by `cat /dev/config`).

"Ramfiles" is an object of name, path pairs of binaries at "path" that will
be baked into the kernel and made available at boot time as a boot file
named "name" (addbootfile(2), the bootdir section of the CONF).
*/
package main

import (
	"flag"
	"fmt"
	"os"
	"strings"
)

var helptext = `
The buildfile is looked for at these positions, in this order:

  ./$arg
  ./$arg/build.json

If the buildfile argument is not provided, it defaults to "build.json".

-clean removes the build's artefacts instead of building (see "Clean").

-D builds only what is out of date (see DEPENDENCIES in the godoc).

After the buildfile, a number of regexps specifying targets may be provided.
If a target matches any supplied regexp, it is acted on. These regexps only
apply to the top-level buildfile.

BUILDFILE

See the build godoc for more information about the buildfile format.

ENVIRONMENT

ARCH is needed. Current acceptable values are: 386 amd64

CC is needed and should be a compiler able to cope with the kernel and
libraries (gcc, clang, ...).  TOOLPREFIX, AR, LD, RANLIB, STRIP and SH are
optional.

PLAN9 may be supplied to point at a 9front tree. The default is to attempt
to find the top level of a git repository.
`

func init() {
	flag.Usage = func() {
		fmt.Fprintf(os.Stderr, "Usage of %s:\n", os.Args[0])
		fmt.Fprintf(os.Stderr, "  %s [options] [buildfile] [target...]\n\n", os.Args[0])
		flag.PrintDefaults()
		fmt.Fprintln(os.Stderr, helptext)
		fmt.Fprintln(os.Stderr, "Tools to be used with current settings:")
		fmt.Fprintf(os.Stderr, "  prefix ($TOOLPREFIX): %q\n", os.Getenv("TOOLPREFIX"))
		for k, v := range tools {
			fmt.Fprintf(os.Stderr, "  %s ($%s): %s\n", k, strings.ToUpper(k), v)
		}
	}
}