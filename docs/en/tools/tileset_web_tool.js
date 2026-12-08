// @ts-nocheck: browser-only script with dynamic DOM APIs and CDN import.
import JSZip from "https://esm.sh/jszip@3.10.1"

const FALLBACK_TEMPLATE = {
  file: "fallback.png",
  tiles: [],
  ascii: [
    { offset: 0, bold: false, color: "BLACK" },
    { offset: 256, bold: true, color: "WHITE" },
    { offset: 512, bold: false, color: "WHITE" },
    { offset: 768, bold: true, color: "BLACK" },
    { offset: 1024, bold: false, color: "RED" },
    { offset: 1280, bold: false, color: "GREEN" },
    { offset: 1536, bold: false, color: "BLUE" },
    { offset: 1792, bold: false, color: "CYAN" },
    { offset: 2048, bold: false, color: "MAGENTA" },
    { offset: 2304, bold: false, color: "YELLOW" },
    { offset: 2560, bold: true, color: "RED" },
    { offset: 2816, bold: true, color: "GREEN" },
    { offset: 3072, bold: true, color: "BLUE" },
    { offset: 3328, bold: true, color: "CYAN" },
    { offset: 3584, bold: true, color: "MAGENTA" },
    { offset: 3840, bold: true, color: "YELLOW" },
  ],
}

const listOrFirst = (values) => (values.length === 1 ? values[0] : values)

const normalizePath = (pathname) => pathname.replaceAll("\\", "/")

const SHEET_DIR_PATTERN = /^pngs_(.+)_(\d+x\d+)$/

const isObject = (value) => value !== null && typeof value === "object" && !Array.isArray(value)

const parseJson = async (files, pathname) => {
  try {
    return JSON.parse(await getRequiredFile(files, pathname).text())
  } catch (error) {
    throw error instanceof SyntaxError ? new Error(`${pathname}: ${error.message}`) : error
  }
}

const canvasToPngBlob = async (canvas) => {
  const blob = await new Promise((resolve) => canvas.toBlob(resolve, "image/png"))
  if (!blob) {
    throw new Error("failed to encode PNG")
  }
  return blob
}

const readImageData = async (file) => {
  const bitmap = await createImageBitmap(file)
  const canvas = document.createElement("canvas")
  canvas.width = bitmap.width
  canvas.height = bitmap.height
  const context = canvas.getContext("2d")
  context.drawImage(bitmap, 0, 0)
  bitmap.close()
  return {
    width: canvas.width,
    height: canvas.height,
    imageData: context.getImageData(0, 0, canvas.width, canvas.height),
  }
}

const createTransparentImageData = (width, height) => new ImageData(width, height)

const composeAtlas = (sprites, spriteWidth, spriteHeight, spritesAcross) => {
  const rows = Math.ceil(sprites.length / spritesAcross)
  const canvas = document.createElement("canvas")
  canvas.width = spriteWidth * spritesAcross
  canvas.height = spriteHeight * rows

  const context = canvas.getContext("2d")
  for (let index = 0; index < sprites.length; index += 1) {
    const column = index % spritesAcross
    const row = Math.floor(index / spritesAcross)
    context.putImageData(sprites[index], column * spriteWidth, row * spriteHeight)
  }

  return canvasToPngBlob(canvas)
}

const buildFileMap = (fileList) => {
  const files = new Map()
  let rootName = ""
  for (const file of fileList) {
    const [root, ...rest] = normalizePath(file.webkitRelativePath || file.name).split("/")
    rootName = root
    files.set(rest.length > 0 ? rest.join("/") : root, file)
  }
  return { files, rootName }
}

const tilesetFolders = (files, filename) =>
  [...files.keys()]
    .filter((path) => path.endsWith(`/${filename}`))
    .map((path) => path.slice(0, -filename.length - 1))
    .filter((dir) => files.has(`${dir}/tile_info.json`) || files.has(`${dir}/tile_config.json`))

const getRequiredFile = (files, pathname) => {
  const file = files.get(pathname)
  if (file) {
    return file
  }
  const parents = tilesetFolders(files, pathname)
  throw new Error(
    parents.length === 0
      ? `missing required file: ${pathname}`
      : `${pathname} is not in the selected folder. Select ${parents.join(" or ")} instead.`,
  )
}

const hasSheetDirs = (files) =>
  [...files.keys()].some((path) => SHEET_DIR_PATTERN.test(path.split("/")[0]))

const selectionError = (files, rootName) => {
  if (SHEET_DIR_PATTERN.test(rootName)) {
    return `You selected the sprite folder ${rootName}. Select the folder that holds ${rootName} and tile_info.json.`
  }
  const parents = [
    ...tilesetFolders(files, "tile_info.json"),
    ...tilesetFolders(files, "tile_config.json"),
  ]
  return parents.length === 0
    ? "Select a folder with tile_info.json or tile_config.json."
    : `The selected folder has no tile_info.json or tile_config.json. Select ${
      [...new Set(parents)].join(" or ")
    } instead.`
}

const missingSheetDirError = (files, rootName, sheetName, sheetDir) => {
  const lines = [`Cannot find the folder ${sheetDir}/ for the sheet ${sheetName}.`]
  const sheetDirs = [...new Set([...files.keys()].map((path) => path.split("/")[0]))]
    .filter((dir) => SHEET_DIR_PATTERN.test(dir))
    .sort()
  const [, sheetBase, sheetSize] = sheetDir.match(SHEET_DIR_PATTERN) ?? []
  const fixHint = (dir) => {
    const [, base, size] = dir.match(SHEET_DIR_PATTERN)
    if (base !== sheetBase && size !== sheetSize) {
      return ` Rename ${dir} to ${sheetDir}.`
    }
    if (base !== sheetBase) {
      return ` Rename ${dir} to ${sheetDir}, or rename "${sheetName}" in tile_info.json to "${base}.png".`
    }
    if (size !== sheetSize) {
      return ` If its sprites are ${size}, set "sprite_width" and "sprite_height" of "${sheetName}" in tile_info.json to match.`
    }
    return ""
  }
  for (const dir of sheetDirs) {
    lines.push(`Found ${dir}/.${fixHint(dir)}`)
  }
  if (sheetDirs.length === 0 && SHEET_DIR_PATTERN.test(rootName)) {
    lines.push(
      `You selected the sprite folder ${rootName}. Move tile_info.json and tileset.txt to its parent folder and select the parent folder.${
        fixHint(rootName)
      }`,
    )
  } else if (sheetDirs.length === 0) {
    lines.push(`Put the sprite PNG and JSON files of ${sheetName} in ${sheetDir}/.`)
  }
  return new Error(lines.join("\n"))
}

const missingSpritesWarnings = (missing, nameToIndex) => {
  const stripIndex = (name) => name.replace(/^\d+_/, "")
  const byStrippedName = new Map()
  for (const name of nameToIndex.keys()) {
    byStrippedName.set(stripIndex(name), name)
  }
  return [...missing].map(([jsonPath, names]) =>
    [
      `${jsonPath}: missing sprites`,
      ...[...names].map((name) => {
        const similar = byStrippedName.get(stripIndex(name))
        return similar ? `  ${name} (found ${similar}.png)` : `  ${name}`
      }),
    ].join("\n")
  )
}

const listSheetFiles = (files, prefix, extension) => {
  const matches = []
  for (const pathname of files.keys()) {
    if (pathname.startsWith(prefix) && pathname.endsWith(extension)) {
      matches.push(pathname)
    }
  }
  matches.sort((left, right) => left.localeCompare(right))
  return matches
}

const convertLayer = (layer, context) => {
  const output = []

  const appendSpriteIndex = (spriteName, target) => {
    if (typeof spriteName === "number") {
      if (spriteName > 0) {
        target.push(spriteName)
        return true
      }
      return false
    }

    if (typeof spriteName !== "string" || !spriteName) {
      return false
    }

    const spriteIndex = context.nameToIndex.get(spriteName) ?? 0
    if (!spriteIndex) {
      const names = context.missing.get(context.jsonPath) ?? new Set()
      context.missing.set(context.jsonPath, names.add(spriteName))
      return false
    }

    context.unreferenced.delete(spriteName)
    target.push(spriteIndex)
    return true
  }

  const convertVariations = (variations) => {
    const converted = []
    if (Array.isArray(variations)) {
      for (const variation of variations) {
        appendSpriteIndex(variation, converted)
      }
    } else {
      appendSpriteIndex(variations, converted)
    }
    return converted
  }

  if (Array.isArray(layer)) {
    for (const part of layer) {
      if (part && typeof part === "object" && "sprite" in part) {
        const convertedSprite = convertVariations(part.sprite)
        if (convertedSprite.length > 0) {
          const convertedPart = structuredClone(part)
          convertedPart.sprite = listOrFirst(convertedSprite)
          output.push(convertedPart)
        }
      } else {
        appendSpriteIndex(part, output)
      }
    }
  } else {
    appendSpriteIndex(layer, output)
  }

  return output
}

const convertTileEntry = (entry, prefix, context) => {
  const converted = structuredClone(entry)
  const ids = Array.isArray(converted.id) ? [...converted.id] : [converted.id]

  if (!ids[0] || (converted.fg === undefined && converted.bg === undefined)) {
    return null
  }

  if (converted.fg !== undefined) {
    const fgLayer = convertLayer(converted.fg, context)
    if (fgLayer.length > 0) {
      converted.fg = listOrFirst(fgLayer)
    } else {
      delete converted.fg
    }
  }

  if (converted.bg !== undefined) {
    const bgLayer = convertLayer(converted.bg, context)
    if (bgLayer.length > 0) {
      converted.bg = listOrFirst(bgLayer)
    } else {
      delete converted.bg
    }
  }

  const additionalTiles = Array.isArray(converted.additional_tiles)
    ? converted.additional_tiles
    : []
  const nestedPrefix = `${ids[0]}_`
  const nextAdditional = []
  for (const additional of additionalTiles) {
    if (!isObject(additional)) {
      context.warn(
        `${context.jsonPath}: skipped ${JSON.stringify(additional)} in additional_tiles of ${
          ids[0]
        }. Each item must be an object with "id" and "fg" or "bg".`,
      )
      continue
    }
    const convertedAdditional = convertTileEntry(additional, nestedPrefix, context)
    if (convertedAdditional) {
      nextAdditional.push(convertedAdditional)
    }
  }
  if (nextAdditional.length > 0) {
    converted.additional_tiles = nextAdditional
  } else {
    delete converted.additional_tiles
  }

  const validIds = []
  for (const id of ids) {
    const fullId = `${prefix}${id}`
    if (!context.processedIds.has(fullId)) {
      context.processedIds.add(fullId)
      validIds.push(id)
    }
  }

  if (validIds.length === 0) {
    return null
  }

  converted.id = listOrFirst(validIds)
  return converted
}

const composeSmallTileset = async (files, rootName, warn) => {
  if (!files.has("tile_info.json") && !files.has("tile_config.json")) {
    throw new Error(selectionError(files, rootName))
  }
  const tileInfo = await parseJson(files, "tile_info.json")
  if (!Array.isArray(tileInfo) || tileInfo.length < 2) {
    throw new Error("tile_info.json must contain base info and one sheet entry")
  }

  const baseInfo = tileInfo[0] ?? {}
  const defaultWidth = baseInfo.width ?? 16
  const defaultHeight = baseInfo.height ?? 16

  const sheetEntries = tileInfo.slice(1)
    .map((entry) => {
      const filename = Object.keys(entry)[0]
      return [filename, entry[filename] ?? {}]
    })

  const fallbackEntry = sheetEntries.find(([, spec]) => spec.fallback)
  const [composeEntry, ...skippedEntries] = sheetEntries.filter(([, spec]) => !spec.fallback)
  if (!composeEntry) {
    throw new Error("tile_info.json does not contain a non-fallback sheet")
  }
  if (skippedEntries.length > 0) {
    warn(
      `Only the first regular sheet, ${composeEntry[0]}, was composed. Skipped: ${
        skippedEntries.map(([name]) => name).join(", ")
      }. Use scripts/tileset.ts to compose all sheets.`,
    )
  }

  const [sheetName, spec] = composeEntry
  const spriteWidth = spec.sprite_width ?? defaultWidth
  const spriteHeight = spec.sprite_height ?? defaultHeight
  const spritesAcross = spec.sprites_across ?? 16

  const sheetBase = sheetName.replace(/\.png$/i, "")
  const sheetDir = `pngs_${sheetBase}_${spriteWidth}x${spriteHeight}`
  const sheetPrefix = `${sheetDir}/`
  if (![...files.keys()].some((path) => path.startsWith(sheetPrefix))) {
    throw missingSheetDirError(files, rootName, sheetName, sheetDir)
  }
  const pngPaths = listSheetFiles(files, sheetPrefix, ".png")
  const jsonPaths = listSheetFiles(files, sheetPrefix, ".json")

  if (pngPaths.length === 0) {
    throw new Error(`no PNG sprites found in ${sheetPrefix}`)
  }

  if (jsonPaths.length === 0) {
    throw new Error(`no tile JSON entries found in ${sheetPrefix}`)
  }

  const parsedFiles = []
  const syntaxErrors = []
  for (const jsonPath of jsonPaths) {
    try {
      parsedFiles.push([jsonPath, await parseJson(files, jsonPath)])
    } catch (error) {
      syntaxErrors.push(error.message)
    }
  }
  if (syntaxErrors.length > 0) {
    throw new Error(`${syntaxErrors.length} JSON files are not valid:\n${syntaxErrors.join("\n")}`)
  }

  const sprites = [createTransparentImageData(spriteWidth, spriteHeight)]
  const nameToIndex = new Map([["null_image", 0]])
  const unreferenced = new Set()

  for (const pngPath of pngPaths) {
    const stem = pngPath.split("/").at(-1).replace(/\.png$/i, "")
    if (nameToIndex.has(stem)) {
      warn(`duplicate sprite name skipped: ${pngPath}`)
      continue
    }

    const image = await readImageData(getRequiredFile(files, pngPath))
    if (image.width !== spriteWidth || image.height !== spriteHeight) {
      throw new Error(
        `${pngPath} is ${image.width}x${image.height}, expected ${spriteWidth}x${spriteHeight}`,
      )
    }

    const nextIndex = sprites.length
    sprites.push(image.imageData)
    nameToIndex.set(stem, nextIndex)
    unreferenced.add(stem)
  }

  const processedIds = new Set()
  const tileEntries = []
  const missing = new Map()

  for (const [jsonPath, parsed] of parsedFiles) {
    const entries = Array.isArray(parsed) ? parsed : [parsed]

    for (const entry of entries) {
      if (!isObject(entry)) {
        warn(`${jsonPath}: skipped ${JSON.stringify(entry)}. Each tile entry must be an object.`)
        continue
      }
      const converted = convertTileEntry(entry, "", {
        warn,
        jsonPath,
        missing,
        nameToIndex,
        processedIds,
        unreferenced,
      })
      if (converted) {
        tileEntries.push(converted)
      }
    }
  }
  missingSpritesWarnings(missing, nameToIndex).forEach(warn)

  for (const spriteName of unreferenced) {
    if (!processedIds.has(spriteName)) {
      tileEntries.push({ id: spriteName, fg: nameToIndex.get(spriteName) })
    }
  }

  const remainder = sprites.length % spritesAcross
  const padding = remainder === 0 ? 0 : spritesAcross - remainder
  for (let index = 0; index < padding; index += 1) {
    sprites.push(createTransparentImageData(spriteWidth, spriteHeight))
  }

  const sheetBlob = await composeAtlas(sprites, spriteWidth, spriteHeight, spritesAcross)
  const maxIndex = sprites.length - 1

  const sheetConfig = {
    file: sheetName,
    "//": `range 1 to ${maxIndex}`,
    tiles: tileEntries,
  }

  const isStandard = spriteWidth === defaultWidth &&
    spriteHeight === defaultHeight &&
    (spec.sprite_offset_x ?? 0) === 0 &&
    (spec.sprite_offset_y ?? 0) === 0 &&
    (spec.pixelscale ?? 1) === 1

  if (!isStandard) {
    sheetConfig.sprite_width = spriteWidth
    sheetConfig.sprite_height = spriteHeight
    sheetConfig.sprite_offset_x = spec.sprite_offset_x ?? 0
    sheetConfig.sprite_offset_y = spec.sprite_offset_y ?? 0
    if ((spec.pixelscale ?? 1) !== 1) {
      sheetConfig.pixelscale = spec.pixelscale
    }
  }

  const fallbackName = fallbackEntry?.[0] ?? "fallback.png"
  const fallbackConfig = structuredClone(FALLBACK_TEMPLATE)
  fallbackConfig.file = fallbackName

  const outputConfig = {
    tile_info: [
      {
        width: defaultWidth,
        height: defaultHeight,
        pixelscale: baseInfo.pixelscale ?? 1,
        iso: baseInfo.iso ?? false,
        retract_dist_min: baseInfo.retract_dist_min ?? -1,
        retract_dist_max: baseInfo.retract_dist_max ?? 1,
      },
    ],
    "tiles-new": [sheetConfig, fallbackConfig],
  }

  return new Map([
    ["tile_config.json", JSON.stringify(outputConfig, null, 2)],
    ["tileset.txt", "JSON: tile_config.json\n"],
    [sheetName, sheetBlob],
  ])
}

const collectIndicesFromLayer = (layer, destination) => {
  if (Array.isArray(layer)) {
    for (const part of layer) {
      if (typeof part === "number" && part >= 0) {
        destination.add(part)
      } else if (part && typeof part === "object" && "sprite" in part) {
        collectIndicesFromLayer(part.sprite, destination)
      }
    }
    return
  }

  if (typeof layer === "number" && layer >= 0) {
    destination.add(layer)
  }
}

const convertLayerToNames = (layer, indexToName) => {
  const output = []

  const appendName = (value, target) => {
    if (typeof value === "number") {
      const name = indexToName.get(value)
      if (name) {
        target.push(name)
      }
      return
    }

    if (Array.isArray(value)) {
      for (const child of value) {
        appendName(child, target)
      }
    }
  }

  if (Array.isArray(layer)) {
    for (const part of layer) {
      if (part && typeof part === "object" && "sprite" in part) {
        const convertedPart = structuredClone(part)
        const names = []
        appendName(part.sprite, names)
        convertedPart.sprite = listOrFirst(names)
        output.push(convertedPart)
      } else {
        appendName(part, output)
      }
    }
  } else {
    appendName(layer, output)
  }

  return output
}

const convertEntryToNames = (entry, indexToName) => {
  const converted = structuredClone(entry)

  const fgNames = convertLayerToNames(converted.fg, indexToName)
  if (fgNames.length > 0) {
    converted.fg = fgNames
  } else {
    delete converted.fg
  }

  const bgNames = convertLayerToNames(converted.bg, indexToName)
  if (bgNames.length > 0) {
    converted.bg = bgNames
  } else {
    delete converted.bg
  }

  if (Array.isArray(converted.additional_tiles)) {
    converted.additional_tiles = converted.additional_tiles
      .map((additional) => convertEntryToNames(additional, indexToName))
      .filter(Boolean)
  }

  const id = Array.isArray(converted.id)
    ? converted.id.join("_").slice(0, 150)
    : String(converted.id ?? "tile")

  return [id, converted]
}

const extractSprite = (sourceCanvas, x, y, width, height) => {
  const canvas = document.createElement("canvas")
  canvas.width = width
  canvas.height = height
  const context = canvas.getContext("2d")
  context.drawImage(sourceCanvas, x, y, width, height, 0, 0, width, height)
  return canvasToPngBlob(canvas)
}

const decomposeSmallTileset = async (files) => {
  const tileConfig = await parseJson(files, "tile_config.json")
  const tileInfo = tileConfig.tile_info ?? []
  const baseInfo = tileInfo[0] ?? {}
  const defaultWidth = baseInfo.width ?? 16
  const defaultHeight = baseInfo.height ?? 16

  const sheets = tileConfig["tiles-new"] ?? []
  const composeSheet = sheets.find((sheet) => sheet.file && Array.isArray(sheet.tiles))
  if (!composeSheet) {
    throw new Error("tile_config.json does not contain a decomposable tilesheet")
  }

  const sheetName = composeSheet.file
  const spriteWidth = composeSheet.sprite_width ?? defaultWidth
  const spriteHeight = composeSheet.sprite_height ?? defaultHeight

  const sheetImage = await readImageData(getRequiredFile(files, sheetName))
  const tilesPerRow = Math.floor(sheetImage.width / spriteWidth)
  const rows = Math.floor(sheetImage.height / spriteHeight)
  const maxIndex = tilesPerRow * rows - 1

  const sourceCanvas = document.createElement("canvas")
  sourceCanvas.width = sheetImage.width
  sourceCanvas.height = sheetImage.height
  sourceCanvas.getContext("2d").putImageData(sheetImage.imageData, 0, 0)

  const indexToName = new Map()
  const usedNames = new Set()

  const safeId = (value) => String(value ?? "tile").replaceAll("/", "_")

  for (const entry of composeSheet.tiles) {
    const indices = new Set()
    collectIndicesFromLayer(entry.fg, indices)
    collectIndicesFromLayer(entry.bg, indices)

    if (Array.isArray(entry.additional_tiles)) {
      for (const additional of entry.additional_tiles) {
        collectIndicesFromLayer(additional.fg, indices)
        collectIndicesFromLayer(additional.bg, indices)
      }
    }

    const ids = Array.isArray(entry.id) ? entry.id : [entry.id]
    const baseName = safeId(ids[0])

    let offset = 0
    const sortedIndices = Array.from(indices).sort((left, right) => left - right)
    for (let position = 0; position < sortedIndices.length; position += 1) {
      const index = sortedIndices[position]
      if (indexToName.has(index)) {
        continue
      }

      let candidate = `${index}_${baseName}_${position + offset}`
      while (usedNames.has(candidate)) {
        offset += 1
        candidate = `${index}_${baseName}_${position + offset}`
      }

      indexToName.set(index, candidate)
      usedNames.add(candidate)
    }
  }

  const outputFiles = new Map()
  const sheetBase = sheetName.replace(/\.png$/i, "")
  const targetPrefix = `pngs_${sheetBase}_${spriteWidth}x${spriteHeight}/images0`

  const sortedIndices = Array.from(indexToName.keys()).sort((left, right) => left - right)
  for (const index of sortedIndices) {
    const name = indexToName.get(index)
    const column = index % tilesPerRow
    const row = Math.floor(index / tilesPerRow)
    if (row >= rows) {
      continue
    }

    const x = column * spriteWidth
    const y = row * spriteHeight
    const spriteBlob = await extractSprite(sourceCanvas, x, y, spriteWidth, spriteHeight)
    outputFiles.set(`${targetPrefix}/${name}.png`, spriteBlob)
  }

  const tileEntries = Array.isArray(composeSheet.tiles) ? composeSheet.tiles : []
  for (let index = 0; index < tileEntries.length; index += 1) {
    const [tileName, converted] = convertEntryToNames(tileEntries[index], indexToName)
    outputFiles.set(`${targetPrefix}/${tileName}_${index}.json`, JSON.stringify(converted, null, 2))
  }

  const tileInfoOut = [
    {
      width: defaultWidth,
      height: defaultHeight,
      pixelscale: baseInfo.pixelscale ?? 1,
      iso: baseInfo.iso ?? false,
      retract_dist_min: baseInfo.retract_dist_min ?? -1,
      retract_dist_max: baseInfo.retract_dist_max ?? 1,
    },
    {
      [sheetName]: {
        "//": `indices 0 to ${maxIndex}`,
      },
    },
  ]

  const fallbackSheet = sheets.find((sheet) => sheet.ascii && sheet.file)
  if (fallbackSheet) {
    tileInfoOut.push({
      [fallbackSheet.file]: {
        fallback: true,
      },
    })
  }

  outputFiles.set("tile_info.json", JSON.stringify(tileInfoOut, null, 2))
  outputFiles.set("tileset.txt", "JSON: tile_config.json\n")

  return outputFiles
}

const createZipBlob = (files) => {
  const zip = new JSZip()
  for (const [pathname, content] of files) {
    zip.file(pathname, content)
  }
  return zip.generateAsync({ type: "blob" })
}

const setupWebTool = () => {
  const input = document.getElementById("tileset-input")
  const runButton = document.getElementById("tileset-run")
  const downloadButton = document.getElementById("tileset-download")
  const logElement = document.getElementById("tileset-log")

  if (!input || !runButton || !downloadButton || !logElement) {
    return
  }

  let zipBlob = null

  const log = (message) => {
    logElement.textContent += `${message}\n`
  }

  const getMode = () => {
    const selected = document.querySelector("input[name='mode']:checked")
    return selected?.value ?? "compose"
  }

  input.addEventListener("change", () => {
    logElement.textContent = ""
    zipBlob = null
    downloadButton.disabled = true
    const { files, rootName } = buildFileMap(input.files)
    if (files.size === 0) {
      return
    }
    const hasTileInfo = files.has("tile_info.json")
    const mode = hasTileInfo && hasSheetDirs(files)
      ? "compose"
      : files.has("tile_config.json")
      ? "decompose"
      : hasTileInfo
      ? "compose"
      : null
    if (!mode) {
      log(`Error: ${selectionError(files, rootName)}`)
      return
    }
    document.querySelector(`input[name='mode'][value='${mode}']`).checked = true
    log(`Selected ${mode} mode.`)
  })

  runButton.addEventListener("click", async () => {
    logElement.textContent = ""
    zipBlob = null
    downloadButton.disabled = true

    if (!input.files || input.files.length === 0) {
      log("Pick a directory first.")
      return
    }

    runButton.disabled = true
    input.disabled = true
    const mode = getMode()
    const warnings = []

    try {
      const { files, rootName } = buildFileMap(input.files)
      const outputFiles = mode === "compose"
        ? await composeSmallTileset(files, rootName, (message) => warnings.push(message))
        : await decomposeSmallTileset(files)

      zipBlob = await createZipBlob(outputFiles)
      downloadButton.disabled = false
      log(`${mode} finished with ${warnings.length} warnings. Download the ZIP.`)
    } catch (error) {
      log(`${mode} failed with ${warnings.length} warnings.`)
      log(`\nError:\n${error instanceof Error ? error.message : String(error)}`)
    } finally {
      runButton.disabled = false
      input.disabled = false
    }
    if (warnings.length > 0) {
      log(`\nWarnings:\n${warnings.join("\n")}`)
    }
  })

  downloadButton.addEventListener("click", () => {
    if (!zipBlob) {
      return
    }

    const mode = getMode()
    const url = URL.createObjectURL(zipBlob)
    const anchor = document.createElement("a")
    anchor.href = url
    anchor.download = `tileset-${mode}-output.zip`
    anchor.click()
    URL.revokeObjectURL(url)
  })
}

setupWebTool()
