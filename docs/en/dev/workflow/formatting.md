# Formatting & Linting

This guide explains how to format and lint code in Cataclysm: Bright Nights.

## Quick Reference

| Scope        | Command               |
| ------------ | --------------------- |
| Staged files | `just fmt`            |
| All files    | `just fmt --all`      |
| Some files   | `just fmt <files...>` |

`just fmt` picks the formatter by file type: astyle or clang-format for C++, and dprint for JSON,
JSONC, Markdown, TypeScript, JavaScript, YAML, CSS and Lua. `just fmt --stdin path` prints stdin
formatted as the file at `path`.

Install [just](https://just.systems/) and [dprint](https://dprint.dev/install/) first:

```sh
curl -fsSL https://dprint.dev/install.sh | sh -s 0.66.3
```

`dprint.json` lists the formatter plugins. dprint downloads them on the first run.

## Automated Formatting

Pull requests are automatically formatted by [autofix.ci](https://autofix.ci). If your code has
style violations, a commit will be pushed to fix them.

> [!TIP]
> To avoid merge conflicts after autofix commits, either:
>
> 1. Run `git pull` to merge the autofix commit, then continue working
> 2. Format locally before pushing, then `git push --force` if needed

## C++ Formatting

Top-level `src/*.cpp` and `src/*.h` files use [astyle](http://astyle.sourceforge.net/). Most other C++ files use [clang-format](https://clang.llvm.org/docs/ClangFormat.html). Formatter-sensitive fixtures such as `tools/clang-tidy-plugin/test/` are left unchanged.

```sh
# Install formatters (Ubuntu/Debian)
sudo apt install astyle clang-format

# Install formatters (Fedora)
sudo dnf install astyle clang-tools-extra

# Install formatters (macOS)
brew install astyle clang-format
```

### Using the helper

```sh
just fmt src/game.cpp
```

If you already have a CMake build tree with `bash` available, `cmake --build <build-dir> --target format` calls the same C++ helper. The style configurations are in `.astylerc` and `.clang-format` at the repository root.

## JSON Formatting

JSON and JSONC files in `data/` are formatted by [dprint](https://dprint.dev/) with
[dprint-plugin-bn-json](https://github.com/cataclysmbn/dprint-plugin-bn-json):

- `.json` files get the Cataclysm JSON style: the top level and its direct children always wrap, and a
  deeper array or object stays on one line if it is at most 120 bytes long, not counting its key and
  indentation.
- `.jsonc` files get the standard dprint JSON style. They can have comments and trailing commas.

```sh
just fmt data/json/items/tool/science.json
```

New `.json` files in `data/json/` and in mod folders are renamed to `.jsonc` when you commit with the
pre-commit hook, and by autofix in pull requests. A moved `.json` file also becomes `.jsonc` if git
still finds the move after the JSONC formatting.

> [!NOTE]
> The `data/names/` directory is excluded from formatting because name files have special formatting
> requirements.

### JSON Syntax Validation

Before formatting, you can validate JSON syntax:

```sh
build-scripts/lint-json.sh
```

This runs Python's `json.tool` on all JSON files to catch syntax errors.

## Markdown & TypeScript Formatting

dprint formats Markdown, TypeScript, JavaScript, YAML and CSS files in `docs/`, `scripts/`,
`build-scripts/`, `.github/`, `.agents/` and the repository root.

```sh
just fmt docs/en/dev/workflow/formatting.md
```

## Lua Formatting

dprint formats Lua files with
[dprint-plugin-stylua](https://github.com/RubixDev/dprint-plugin-stylua).

```sh
just fmt data/lua/lib/ui.lua
```

## Dialogue Validation

NPC dialogue files have additional validation:

```sh
tools/dialogue_validator.py data/json/npcs/* data/json/npcs/*/* data/json/npcs/*/*/*
```

## Pre-commit Workflow

Install the optional pre-commit hook with [`prek`](https://github.com/j178/prek):

```sh
prek install
# or
just hooks-setup
```

When you commit, the hook runs `just fmt`: it renames new `.json` data files to `.jsonc`, and dprint
and the C++ formatters format only the staged created/updated files. Formatted staged
files are re-added so the commit includes the formatted result.

To run the same formatting manually against staged files:

```sh
just fmt
```

Before committing without the hook, run these checks:

```sh
# Format staged files
just fmt

# Format all formattable files
just fmt --all
```

## CI Integration

The CI pipeline runs these checks automatically:

1. **JSON syntax validation** - `build-scripts/lint-json.sh`
2. **Formatting** - `dprint check`, except `.github/`, which autofix cannot change
3. **Dialogue validation** - `tools/dialogue_validator.py`

If any check fails, the build will fail. Use the commands above to fix issues locally before
pushing.

## Editor Integration

### VS Code

Use the repository helper for C++ and the dprint extension for the other files:

- **C++**: run `just fmt <files>`
- **dprint**: [dprint](https://marketplace.visualstudio.com/items?itemName=dprint.dprint)

### Visual Studio

Install the formatters once from PowerShell. LLVM provides `clang-format` and `clang-tidy`.

```powershell
Set-ExecutionPolicy -ExecutionPolicy RemoteSigned -Scope CurrentUser
irm get.scoop.sh | iex
scoop install llvm astyle
clang-format --version
clang-tidy --version
astyle --version
```

If Scoop is already installed, run only `scoop install llvm astyle`. If any version command is not
found, close and reopen PowerShell and Visual Studio so they reload `PATH`.

After installing the tools:

1. Open the repository folder in Visual Studio as a CMake project.
2. Configure CMake. If Visual Studio already configured the project before installing the formatters,
   reconfigure the CMake cache.
3. Open **View > Other Windows > CMake Targets View**.
4. Build the `format` target before committing.

Visual Studio's normal **Format Document** command does not run repository style. Run `just fmt <files>`
in a terminal; the CMake `format` target is a wrapper for environments with `bash` available.

### Vim/Neovim

Use the helper instead of calling astyle or clang-format directly:

```vim
autocmd BufWritePre *.cpp,*.h,*.json,*.jsonc,*.lua,*.md,*.ts !just fmt %
```

## Troubleshooting

### C++ formatter not found

Make sure `astyle` and `clang-format` are installed and in your PATH:

```sh
# Check if formatters are available
which astyle
which clang-format

# Install if missing (Ubuntu/Debian)
sudo apt install astyle clang-format
```

Then rerun:

```sh
build-scripts/format-cpp.sh
```

### C++ formatters produce different results

Use the repository helper from the repository root so each file goes through the right formatter:

```sh
just fmt <files>
```
