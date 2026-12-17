# Updating documentation

To update the documentation site, you need to:

- [learn markdown in y minutes](https://learnxinyminutes.com/docs/markdown/)
- [create a github account](https://github.com/join) as the source code for docs site is hosted on
  github.

## Browser

![edit page](img/edit.webp)

1. Click the `Suggest an edit` pencil icon at the top right of the page.

![alt text](img/github-edit.webp)

2. You will be redirected to the github page of the documentation site. You can edit and preview your changes here.

> [!NOTE]
>
> `.md` in `CONTRIBUTING.md` stands for markdown files.

![propose changes window](https://github.com/scarf005/Cataclysm-BN/assets/54838975/d4a06795-1680-4706-a84c-072346bff109)

3. Click the `Commit changes...` button on the top right corner to [commit your changes](https://github.com/git-guides/git-commit). Make sure to

- Write a short and descriptive `Commit message`
- Check the `Create a new branch for this commit and start a pull request` checkbox.

![comparing changes page](https://github.com/scarf005/Cataclysm-BN/assets/54838975/3551797e-847b-45fe-8869-8b0b15bfb948)

4. You will be redirected to the `Comparing changes` page. Click the `Create pull request` button to [create a pull request](contributing.md#pull-request-notes).

![open a pull request page](https://github.com/scarf005/Cataclysm-BN/assets/54838975/2a987c19-b165-43c2-a5a2-639f22202926)

5. Click the `Create pull request` button to [open a PR](contributing.md#pull-request-notes). It's okay to leave the PR body empty for small changes.

## Local development

> [!NOTE]
>
> This section assumes you have some knowledge of [git](https://git-scm.com). You can learn it as you go.

To run the documentation site locally, install [mdBook](https://rust-lang.github.io/mdBook/guide/installation.html).

### Setup dev server

```sh
(Cataclysm-BN) $ just docs
```

Open `http://localhost:3000`. The page reloads when you save a file.

### Add a page

Add each new page to [`docs/en/SUMMARY.md`](https://github.com/cataclysmbn/Cataclysm-BN/blob/main/docs/en/SUMMARY.md). The sidebar shows only the pages listed there.

Put the page in the folder of its topic, such as `mod/json/items/` for an item JSON reference or guide. When you move or rename a page, add its old URL to `[output.html.redirect]` in `docs/book.toml`. Readers who open the old URL then go to the new page.

### Automated page generation

Lua and CLI docs are generated from the source code. You get new copies each time `cataclysm-bn-tiles` is relinked, except in cross builds. To turn this off, set the CMake option `LUA_DOCS_ON_BUILD` to `OFF`.

To generate them by hand, go to the project root and run:

```sh
(Cataclysm-BN) $ ./cataclysm-bn-tiles --cli-doc docs/en/dev/reference/cli_options.md
(Cataclysm-BN) $ ./cataclysm-bn-tiles --lua-doc docs/en/mod/lua/reference/lua.md --lua-types lua_annotations.lua
```

This regenerates `docs/en/dev/reference/cli_options.md`, `docs/en/mod/lua/reference/lua.md` and `lua_annotations.lua` (used for Lua IDE autocompletion).

## License

- By contributing to markdown files (including, but not limited to `.md` files), you agree to license your contributions under [CC-BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/), the same license as the game.

- By contributing to source code of documentation page (including, but not limited to `.js` and `.toml` files), you agree to license your contributions under [AGPL 3.0](https://www.gnu.org/licenses/agpl-3.0.en.html).
