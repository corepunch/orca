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
        end
    end
    verifyReaderImage(a.image)
    for _, section in ipairs(a.sections) do verifyReaderImage(section.image) end
    assert(type(a.question) == 'string' and a.question:sub(-1) == '?', a.id)
    assert(#a.sections > 0 and #a.sources > 0, a.id)
end
for _, a in ipairs(articles) do assert(not a.related or (a.related ~= a.id and seen[a.related]), a.id) end
print(('PASS: %d offline article IDs, unique riddles, cover/room-icon paths and related links'):format(#articles))
