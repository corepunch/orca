-- Shared by the library, Question Hunt and the passport. Unillustrated
-- articles are readable from day one; their room icon stands in for a photo.
local slug = require("encarta/Scripts/Category").slug
local CoverArt = {}
function CoverArt.thumbnail(path)
    return (path:gsub("/Images/([^/]+)$", "/Images/Thumbs/%1"))
end
function CoverArt.set(tile, article)
    local art = article.cover or (article.image and article.image.path)
    local image = assert(tile:findChild("Art", true))
    local mark = assert(tile:findChild("Icon", true))
    image.Visible, mark.Visible = art ~= nil, art == nil
    if art then image.Src = CoverArt.thumbnail(art)
    else mark.Source = "encarta/Icons/" .. slug(article.category) .. ".svg" end
end
return CoverArt
