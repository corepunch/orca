-- Encarta's block subset of Markdown. Never evaluate markup or fetch links.
local fields = {
    category = true, subject = true, keywords = true, related = true, cover = true,
    year = true, era = true, riddle = true, answer = true,
}

return function(path, source)
    local function check(ok, message)
        if not ok then error(path .. ": " .. message, 2) end
        return ok
    end

    local id = check(path:match("^%w+/([a-z0-9%-]+)%.md$"), "expected Subject/article-id.md")
    local header, body = source:gsub("\r\n", "\n"):match("^%-%-%-\n(.-)\n%-%-%-\n(.*)$")
    check(header, "missing metadata between --- lines")
    local meta = {}
    for line in header:gmatch("[^\n]+") do
        local key, value = line:match("^(%a+):%s+(.+)$")
        check(fields[key] and not meta[key], "unknown or repeated field in " .. line)
        -- Single quotes keep colons in riddles valid in Markdown front matter.
        if value:sub(1, 1) == "'" then
            local quoted = check(value:match("^'(.+)'$"), "unclosed or empty " .. key)
            value = quoted:gsub("''", "'")
        end
        meta[key] = value
    end
    check(meta.category and meta.keywords and meta.riddle and meta.answer, "missing metadata")
    local article = {
        id = id, category = meta.category, subject = meta.subject, keywords = meta.keywords,
        related = meta.related, cover = meta.cover, hunt = {meta.riddle, meta.answer},
        sections = {}, sources = {},
    }
    if meta.year or meta.era then
        check(meta.era and math.tointeger(meta.year), "expected year and era")
        article.era = {year = tonumber(meta.year), label = meta.era}
    end

    local current, sources, paragraph = article, false, {}
    local function flush()
        if #paragraph == 0 then return end
        local text = table.concat(paragraph, " ")
        if current == article then
            check(article.title and not article.question and text:sub(-1) == "?", "expected one cover question")
            article.question = text
        else
            current[#current + 1] = text
        end
        paragraph = {}
    end

    for raw in (body .. "\n"):gmatch("([^\n]*)\n") do
        local line = raw:match("^%s*(.-)%s*$")
        if line == "" or line:match("^[#>!]") or line:match("^%- ") then flush() end
        if line == "" then
            -- A blank line ends a paragraph and therefore a reader page.
        elseif sources then
            table.insert(article.sources, check(line:match("^%- (.+)$"), "expected a source list"))
        elseif line == "## Sources" then
            sources = true
        elseif line:match("^# ") then
            check(not article.title, "duplicate title")
            article.title = line:sub(3)
        elseif line:match("^#") then
            check(article.question and line:match("^## .+%?$"), "expected a question heading")
            current = {line:sub(4)}
            table.insert(article.sections, current)
        elseif line:match("^!") then
            local caption, file, option = line:match('^!%[(.+)%]%(%.%./%.%./Images/([%w_.%-]+)(.-)%)$')
            check(file and not current.image, "expected one local image with caption")
            local layout = option:match('^ "(%a+)"$')
            check(option == "" or (current ~= article and (layout == "specimen" or layout == "sequence")),
                "expected a specimen or sequence on a section")
            current.image = {path = "encarta/Images/" .. file, caption = caption, layout = layout}
        elseif line:match("^%- !") then
            local label, file, detail = line:match("^%- !%[(.+)%]%(%.%./%.%./Images/([%w_%-/]+%.jpg)%) (.+)$")
            check(current.image and current.image.layout == "sequence" and label, "invalid sequence stage")
            local image = current.image
            image.stages = image.stages or {}
            table.insert(image.stages, {label = label, path = "encarta/Images/" .. file, detail = detail})
        elseif line:match("^%- ") then
            local x, y, title, text = line:match("^%- %(([%d.]+), ([%d.]+)%) %*%*(.-)%*%* (.+)$")
            x, y = tonumber(x), tonumber(y)
            check(current.image and current.image.layout ~= "sequence" and x and y and x <= 1 and y <= 1, "invalid image spot")
            local image = current.image
            image.spots = image.spots or {}
            table.insert(image.spots, {x, y, title, text})
        elseif line:match("^>") then
            local label, text = line:match("^> %*%*(.-)%*%* (.+)$")
            local key = ({["Wow!"] = "wow", ["Try this"] = "try"})[label]
            check(current ~= article and key and not current[key], "invalid or repeated callout")
            current[key] = text
        else
            table.insert(paragraph, line)
        end
    end
    flush()
    check(#article.sections > 0 and #article.sources > 0, "missing sections or sources")
    for _, section in ipairs(article.sections) do
        check(#section >= 2, "missing answer for " .. section[1])
        local image = section.image
        if image and image.layout == "sequence" then
            check(image.stages and #image.stages >= 2 and #section > 2, "sequence needs stages and a second page")
        elseif image and image.layout == "specimen" then
            check(image.spots, "specimen needs labelled points")
            local last = 0
            for _, point in ipairs(image.spots) do
                check(point[2] > last and point[2] < 1, "list specimen labels from top to bottom")
                last = point[2]
            end
        end
    end
    return article
end
