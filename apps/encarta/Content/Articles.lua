-- One ordered list for the offline reader, passport, hunt and editorial tools.
local parse = require "encarta/Scripts/Article"
local fs = package.loaded["orca.filesystem"]

-- Plain Lua (content tests and the narration generator) uses the same files.
local directory
if not fs then
    local module = assert(package.searchpath("encarta/Content/Articles", package.path))
    directory = module:gsub("Articles%.lua$", "")
end

local function read(name)
    local path = "encarta/Content/" .. name
    if fs then return assert(fs.readTextFile(path), path) end
    local file <close> = assert(io.open(directory .. name, "rb"))
    return file:read("a")
end

local articles = {}
for path in read("index.txt"):gmatch("%S+") do
    articles[#articles + 1] = parse(path, read(path))
end
return articles
