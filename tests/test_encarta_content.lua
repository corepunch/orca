-- Portable checks for article authors. No window, app services, or network.
package.path = 'apps/?.lua;' .. package.path
local articles = require 'encarta/Content/Articles'
local art = require 'encarta/Scripts/CoverArt'
local slug = require("encarta/Scripts/Category").slug
local seen, hunts = {}, {}
local function exists(name)
    local f = io.open('apps/' .. name, 'rb'); if not f then return false end
    f:close(); return true
end
for _, a in ipairs(articles) do
    assert(a.id:match('^[a-z0-9][a-z0-9%-]*$') and not seen[a.id], a.id)
    local room = slug(a.category)
    assert(room:match('^[a-z0-9][a-z0-9%-]*$') and exists('encarta/Icons/' .. room .. '.svg'), a.category)
    assert(type(a.hunt[1]) == 'string' and not hunts[a.hunt[1]], a.id)
    seen[a.id], hunts[a.hunt[1]] = true, true
    local nodes = { Art = {}, Icon = {} }
    art.set({findChild = function(_, name) return nodes[name] end}, a)
    if a.cover or a.image then
        assert(nodes.Art.Visible and not nodes.Icon.Visible and exists(nodes.Art.Src), a.id)
    else
        assert(not nodes.Art.Visible and nodes.Icon.Visible and exists(nodes.Icon.Source), a.id)
    end
    -- A valid cover thumbnail must not hide a missing full reader image.
    local function verifyReaderImage(image)
        if image then
            assert(type(image.path) == 'string' and exists(image.path),
                ('%s: missing reader image %s'):format(a.id, tostring(image.path)))
            for _, stage in ipairs(image.stages or {}) do verifyReaderImage(stage) end
        end
    end
    verifyReaderImage(a.image)
    for _, section in ipairs(a.sections) do verifyReaderImage(section.image) end
    assert(type(a.question) == 'string' and a.question:sub(-1) == '?', a.id)
    assert(#a.sections > 0 and #a.sources > 0, a.id)
end
for _, a in ipairs(articles) do assert(not a.related or (a.related ~= a.id and seen[a.related]), a.id) end
print(('PASS: %d offline article IDs, unique riddles, cover/room-icon paths and related links'):format(#articles))

-- Exercise the editor format without depending on the contents of a real article.
local parse = require "encarta/Scripts/Article"
local sample = [[---
category: Earth
keywords: rain
riddle: What falls?
answer: 'It''s water: rain.'
year: -20
era: Long ago
---

# Rain

Where does rain come from?

## What is a drop?
![A drop](../../Images/water.jpg)
- (0.25, 0.6) **Drop** A bead of water.

Here is a
small drop.

Watch it fall.

> **Wow!** It moves.
> **Try this** Look up.

## Sources
- https://example.org/rain
]]
local parsed = parse("Earth/rain.md", sample:gsub("\n", "\r\n"))
local section = parsed.sections[1]
assert(parsed.hunt[2] == "It's water: rain.")
assert(parsed.id == "rain" and parsed.era.year == -20 and parsed.hunt[1] == "What falls?")
assert(#section == 3 and section[2] == "Here is a small drop." and section[3] == "Watch it fall.")
assert(section.image.path == "encarta/Images/water.jpg" and section.image.spots[1][2] == 0.6)
assert(section.wow == "It moves." and section.try == "Look up.")
local portrait = sample:gsub('water.jpg%)', 'water.jpg "specimen")')
local specimen = parse("Earth/rain.md", portrait).sections[1].image
assert(specimen.layout == "specimen" and specimen.spots[1][3] == "Drop")
local sequence = sample:gsub('water.jpg%)', 'water.jpg "sequence")'):gsub('%- %(0.25, 0.6%)[^\n]+', [[- ![Cloud](../../Images/Thumbs/cloud.jpg) Tiny drops float.
- ![Rain](../../Images/water.jpg) Heavy drops fall.]])
local cycle = parse("Earth/rain.md", sequence).sections[1].image
assert(cycle.layout == "sequence" and cycle.stages[1].path == "encarta/Images/Thumbs/cloud.jpg")
assert(cycle.stages[2].label == "Rain" and cycle.stages[2].detail == "Heavy drops fall.")
for _, bad in ipairs({
    portrait:gsub("specimen", "poster"),
    portrait:gsub("Here is a", "- (0.25, 0.3) **Cloud** Tiny drops.\n\nHere is a"),
    sequence:gsub("%- !%[Rain%][^\n]+", ""),
    sequence:gsub("Watch it fall.", ""),
    sample:gsub("category:", "typo:"),
    sample:gsub("0%.25", "1.25"),
    sample:gsub("%.%.%/%.%.%/Images/", "https://example.org/"),
    (sample:gsub("## Sources.*", "")),
}) do
    local ok, err = pcall(parse, "Earth/rain.md", bad)
    assert(not ok and err:find("Earth/rain.md", 1, true), "identify malformed article by path")
end
print("PASS: Markdown paragraphs, images, spots, activities, dates and invalid input")
