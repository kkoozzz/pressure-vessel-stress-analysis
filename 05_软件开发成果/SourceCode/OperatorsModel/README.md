# CalculiX solver integration prototype
This directory contains member 4's CalculiX adapter prototype. It generates `.inp` files, invokes `ccx`, parses `.dat` and `.frd`, handles failures, and compares stresses with thin-wall theory.
The current commit contains the interface and automated tests. A real mesh and CalculiX run will be added in the next integration step. Do not commit `ccx.exe` or machine-specific absolute paths.
