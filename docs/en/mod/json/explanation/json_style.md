# JSON Style Guide (Unstable)

Like in [C++ Code Style](../../../dev/explanation/code_style.md), the JSON styling policy is to
update JSON as it is added or edited, and in relatively small chunks otherwise in order to prevent
undue disruption to development.

## JSONC files

`.jsonc` files can have `//` and `/* */` comments and trailing commas. They use the standard
[dprint JSON style](https://dprint.dev/plugins/json/), not the style below.

## JSON Example

This example outlines most of the styling features:

```json
[
  {
    "type": "foo",
    "id": "example",
    "short_array": [1, 2, 3, 4, 5],
    "short_object": {
      "item_a": "a",
      "item_b": "b"
    },
    "long_array": [
      "a really long string to illustrate line wrapping, ",
      "which occurs if the line is longer than 120 characters"
    ],
    "nested_array": [
      [
        ["item1", "value1"],
        ["item2", "value2"],
        ["item3", "value3"],
        ["item4", "value4"],
        ["item5", "value5"],
        ["item6", "value6"]
      ]
    ]
  }
]
```

Indention is two spaces. All JSON delimiters except comma and colon are surrounded by whitespace
(either a space or a newline). Comma and colon are followed by whitespace. Object entries are always
newline-separated. Array entries are newline-separated if the resulting array would exceed 120
characters otherwise (including indention). Line breaks occur after open brackets, close brackets,
or entries.

## Formatting tool

[dprint](https://dprint.dev/) formats the JSON files in `data/` with
[dprint-plugin-bn-json](https://github.com/cataclysmbn/dprint-plugin-bn-json). Run `just fmt`
in the main repo directory to format the staged files, or give paths to format some files:
`just fmt data/json/items/tool/science.json`. If `just` is unavailable, run `dprint fmt` instead.

You can also paste JSON into the dprint playground that the plugin's README links to.
