# Native build recipes

The MuPDF recipe, version pin and patch files were copied from
`okular-mupdf-ng/cmake` during Paperbox's standalone build integration. They
retain their upstream license headers. Paperbox uses module-relative source and
build directories, and only applies patches to MuPDF sources inside this project.
External source trees are checked for the patches without modification.

The build uses the vendored zpp, xxHash, Boko and signature font.
MuPDF sources and Cargo's registry cache are external build inputs; configuring
or building Paperbox does not fetch them. The C++ host interface is available through the build-tree target.
