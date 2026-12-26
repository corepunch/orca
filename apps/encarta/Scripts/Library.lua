local CoverArt = require "encarta/Scripts/CoverArt"
local fs = require "orca.filesystem"
local ui = require "orca.UIKit"
local articles = require "encarta/Content/Articles"
local ReadAloud = require "encarta/Scripts/ReadAloud"
local recordings = require "encarta/Narration/Timings"
local Passport = require "encarta/Scripts/Passport"
local Study = require "encarta/Scripts/Study"
local Hunt = require "encarta/Scripts/Hunt"

local Controller = {}
local FEATURED = "octopus"
local byID, categories = {}, {}
for _, article in ipairs(articles) do
    byID[article.id] = article
    if not categories[article.category] then
        categories[article.category] = true
        categories[#categories + 1] = article.category
    end
end

local slug = require("encarta/Scripts/Category").slug

local function control(node, name)
    return assert(node:findChild(name, true), name)
end

local function prefab(name)
    return assert(fs.loadObject("encarta/Prefabs/" .. name), name)
end

local function clear(parent)
    for child in parent.children do child:removeFromParent() end
end

function Controller:card(article)
    local card = prefab("QuestionCard")
    card.Name = "Open_" .. article.id
    card.StyleClass = "card cat-" .. slug(article.category)
    CoverArt.set(card, article)
    control(card, "Question").Text = article.question
    control(card, "Title").Text = article.title
    card.Click = function() self:openArticle(article.id) end
    return card
end

function Controller:cover(article)
    local cover = prefab("Cover")
    cover.Name = "Cover_" .. article.id
    cover.StyleClass = "cover cat-" .. slug(article.category)
    control(cover, "Title").Text = article.title
    CoverArt.set(cover, article)
    cover.Click = function() self:openArticle(article.id) end
    return cover
end

-- Search reads a child's sentence. Filler words ("I want to know about
-- the…") are dropped; every other word must match a word of the article: its
-- start ("dino"), its singular ("castles"), or the word with one slip in a
-- longer word ("napolean", two slips from eight letters).
local FILLER = {}
for word in ([[a about an and are at can could did do does find for from i
    in is it know learn me my of on please show tell the to wanna want was
    were what when where which who why how you]]):gmatch("%a+") do FILLER[word] = true end

local function slips(a, b, limit)
    if math.abs(#a - #b) > limit then return limit + 1 end
    local previous = {}
    for j = 0, #b do previous[j] = j end
    for i = 1, #a do
        local row, best = { [0] = i }, i
        for j = 1, #b do
            local cost = a:byte(i) == b:byte(j) and 0 or 1
            row[j] = math.min(previous[j] + 1, row[j - 1] + 1, previous[j - 1] + cost)
            best = math.min(best, row[j])
        end
        if best > limit then return limit + 1 end
        previous = row
    end
    return previous[#b]
end

-- Only remove the e from plurals whose singular needs it removed.
-- "ages" means "age", not "ag" (which also matched "Long Ago").
local function singular(word)
    if #word <= 3 then return word end
    if word:match("ies$") then return word:sub(1, -4) .. "y" end
    if word:match("ches$") or word:match("shes$") or word:match("sses$")
        or word:match("[xz]es$") then return word:sub(1, -3) end
    if not word:match("ss$") then return (word:gsub("s$", "")) end
    return word
end

local function wordMatches(word, words)
    local stem = singular(word)
    local limit = #word >= 8 and 2 or #word >= 5 and 1 or 0
    for _, candidate in ipairs(words) do
        if candidate:sub(1, #word) == word or candidate:sub(1, #stem) == stem then return true end
        if limit > 0 and slips(word, candidate, limit) <= limit then return true end
    end
    return false
end

local searchWords = {}
local function articleWords(article)
    if searchWords[article] then return searchWords[article] end
    local parts = { article.title, article.question, article.category, article.keywords, article.subject }
    for _, section in ipairs(article.sections) do parts[#parts + 1] = section[1] end
    local words = {}
    for word in table.concat(parts, " "):lower():gsub("’", "'"):gmatch("[%w']+") do words[#words + 1] = word end
    searchWords[article] = words
    return words
end

local function matches(article, query, category)
    if category and article.category ~= category then return false end
    local words = articleWords(article)
    for word in query:gsub("’", "'"):gmatch("[%w']+") do
        if not FILLER[word] and not wordMatches(word, words) then return false end
    end
    return true
end

-- The Time Machine lists everything that happened at a time, oldest first.
local timeline = {}
for _, article in ipairs(articles) do
    if article.era then timeline[#timeline + 1] = article end
end
table.sort(timeline, function(a, b) return a.era.year < b.era.year end)

function Controller:refresh()
    local view = self.view
    local wall, shelf = control(view, "Topics"), control(view, "Shelf")
    local study = self.mode == "study"
    self:setReaderVisible(self.current ~= nil)
    wall.Visible, shelf.Visible = self.mode == "wall" or self.mode == "time", self.mode == "shelf"
    control(view, "Categories").Visible = not study
    control(view, "Featured").Visible = not study and self.query == "" and not self.category
    if study then return end

    clear(wall)
    clear(shelf)
    local count, time = 0, self.mode == "time"
    for _, article in ipairs(time and timeline or articles) do
        if matches(article, self.query, self.category) then
            count = count + 1
            local card = self:card(article)
            if time then control(card, "Title").Text = article.era.label .. "  ·  " .. article.title end
            wall:addChild(card)
            shelf:addChild(self:cover(article))
        end
    end
    local title = self.mode == "shelf" and "On the shelf" or time and "Time Machine: oldest first" or "Big questions"
    if self.query ~= "" then title = "Search results"
    elseif self.category then title = self.category end
    control(view, "CatalogTitle").Text = title
    control(view, "ResultCount").Text = (count == 1 and "1 ARTICLE" or count .. " ARTICLES")
    control(view, "EmptyResults").Visible = count == 0
end

function Controller:filter(query)
    query = (query or ""):lower():match("^%s*(.-)%s*$")
    if query == self.query then return end
    self.query = query
    -- Typing a question leaves the study for the wall, where results show.
    if query ~= "" and self.mode == "study" then return self:setMode("wall") end
    control(self.view, "ClearSearch").Visible = query ~= ""
    self:refresh()
end

function Controller:setCategory(category)
    self.category = category
    for name, chip in pairs(self.chips) do
        chip.StateClasses = (category or "All") == name and "chip-on" or ""
    end
    self:refresh()
end

-- The library has three views: the study, the wall of questions and the
-- bookshelf.
function Controller:setMode(mode)
    self.study:closeDrawer(true)
    self.mode = mode
    for name, button in pairs({ study = "ShowStudy", wall = "ShowWall", shelf = "ShowShelf", time = "ShowTime" }) do
        control(self.view, button).StateClasses = name == mode and "view-on" or ""
    end
    control(self.view, "ClearSearch").Visible = self.query ~= ""
    self:closeBubble()
    self:refresh()
end

-- Study ---------------------------------------------------------------------

-- Each object in the study stands for a category. Tapping one opens a bubble
-- with a few of its questions and the way to all of them.
local BUBBLE_QUESTIONS = 3

function Controller:closeBubble()
    control(self.view, "Bubble").Visible = false
    if self.bubbleObject then self.bubbleObject.StateClasses = "" end
    self.bubbleObject = nil
end

function Controller:openBubble(category, object)
    self.study:closeDrawer(false)
    self:closeBubble()
    local view, list = self.view, control(self.view, "BubbleList")
    clear(list)
    local total = 0
    for _, article in ipairs(articles) do
        if article.category == category then
            total = total + 1
            if total <= BUBBLE_QUESTIONS then
                local item = prefab("BubbleItem")
                item.Name = "Bubble_" .. article.id
                control(item, "Label").Text = article.question
                item.Click = function() self:openArticle(article.id) end
                list:addChild(item)
            end
        end
    end
    control(view, "BubbleTitle").Text = category
    local all = control(view, "BubbleAll")
    all.Text = total == 1 and "See this article" or ("See all %d articles"):format(total)
    all.Click = function()
        self:setCategory(category)
        self:setMode("wall")
    end
    self.bubbleObject = object
    object.StateClasses = "object-on"
    control(view, "Bubble").Visible = true
end

-- A wing below the room opens what has no exhibit of its own: the Time
-- Machine, and each category without an object in the room.
local function booksIn(category)
    local n = 0
    for _, article in ipairs(articles) do
        if not category or article.category == category then n = n + 1 end
    end
    return n
end

local function makeWing(name, iconName, detail, open)
    local wing = prefab("Wing")
    wing.Name = "Wing_" .. slug(name)
    wing.StyleClass = "wing wing-" .. slug(name)
    control(wing, "WingIcon").Source = "encarta/Icons/" .. iconName .. ".svg"
    control(wing, "WingName").Text = name
    control(wing, "WingDetail").Text = detail
    wing.Click = open
    return wing
end

-- Leave room for the daily postcard. Two comfortable subject targets per
-- page work in both orientations; the page arrows remain keyboard buttons.
function Controller:showWingPage(page)
    local pages = math.ceil(#self.wingList / 2)
    self.wingPage = math.min(pages, math.max(1, page))
    local first = (self.wingPage - 1) * 2 + 1
    local wings = control(self.view, "Wings")
    clear(wings)
    for i = first, math.min(first + 1, #self.wingList) do
        wings:addChild(makeWing(table.unpack(self.wingList[i])))
    end
    control(self.view, "PreviousWings").Visible = self.wingPage > 1
    control(self.view, "NextWings").Visible = self.wingPage < pages
end

local function books(n) return n == 1 and "1 book" or n .. " books" end

function Controller:addObjects()
    self.wingList = {}
    local function addWing(name, icon, detail, open)
        self.wingList[#self.wingList + 1] = { name, icon, detail, open }
    end
    addWing("Time Machine", "time-machine", ("%s, oldest first"):format(books(#timeline)), function()
        self:setCategory(nil)
        self:setMode("time")
    end)
    for _, category in ipairs(categories) do
        local object = self.view:findChild("Object_" .. slug(category), true)
        if object then
            object.Click = function() self:openBubble(category, object) end
        else
            addWing(category, slug(category), books(booksIn(category)), function()
                self:setCategory(category)
                self:setMode("wall")
            end)
        end
    end
    -- Invisible children do not occupy a Grid track. Keep the two slots in
    -- place so a hidden Previous button cannot move Wings into an auto track.
    local stepWidth = #self.wingList > 2 and 44 or 0
    control(self.view, "PreviousWingSlot").Width = stepWidth
    control(self.view, "NextWingSlot").Width = stepWidth
    control(self.view, "PreviousWings").Click = function() self:showWingPage(self.wingPage - 1) end
    control(self.view, "NextWings").Click = function() self:showWingPage(self.wingPage + 1) end
    self:showWingPage(1)
    local featured = byID[FEATURED]
    control(self.view, "PostcardQuestion").Text = featured.question
    control(self.view, "PostcardImage").Src = CoverArt.thumbnail(featured.cover or featured.image.path)
end

function Controller:addChips()
    local row = control(self.view, "Categories")
    local columns
    if #categories <= 8 then
        row.StyleClass = "chips compact-chips"
        local compact = {}
        for i = 1, #categories + 1 do compact[i] = "auto" end
        columns = '"' .. table.concat(compact, " ") .. '"'
    else
        columns = 'IF(STEP(900, {Screen.Width}), "1fr 1fr 1fr 1fr 1fr", IF(STEP(640, {Screen.Width}), "1fr 1fr 1fr 1fr", "1fr 1fr"))'
    end
    assert(row:attachPropertyProgram("Grid.Columns", columns, "Expression", true))
    self.chips = {}
    for _, name in ipairs({ "All", table.unpack(categories) }) do
        local chip = prefab("Chip")
        chip.Name = "Category_" .. slug(name)
        chip.Text = name
        chip.StyleClass = name == "All" and "chip" or "chip chip-" .. slug(name)
        chip.Click = function() self:setCategory(name ~= "All" and name or nil) end
        self.chips[name] = chip
        row:addChild(chip)
    end
end

-- `passportPath` says where stamps are kept; the app's own folder if absent.
function Controller.mount(view, openAudio, passportPath)
    local self = setmetatable({ view = view, history = {}, query = "", mode = "study", home = "LibraryScroll" }, { __index = Controller })
    self.study = Study.mount(control(view, "Study"), function(destination)
        if destination == "hunt" or destination == "passport" then
            self:openHunt(destination)
        else
            self:setMode(destination)
        end
    end)
    self.study:wireControls(function() self:closeBubble() end)
    self.study:selectRoom("Nature")
    self.passport = Passport.open(passportPath)
    self.hunt = Hunt.new(view, articles, self.passport, function(id) self:openArticle(id) end)
    self.readAloud = ReadAloud.new(view, openAudio)
    self.readAloud.onBlock = function(block) self:follow(block) end
    control(view, "FeaturedQuestion").Text = byID[FEATURED].question
    self:addChips()
    self:addObjects()
    self:watchSwipes()
    self:setCategory(nil)
    self:setMode("study")
    local search = control(view, "Search")
    self:filter(search.Text)
    search.onTextChanged = function(_, text) self:filter(text) end
    for name, action in pairs({
        ClearSearch = self.clearQuery, OpenFeatured = self.openFeatured,
        ShowStudy = self.showStudy,
        ShowWall = function() self:setMode("wall") end, ShowShelf = function() self:setMode("shelf") end,
        ShowTime = function() self:setMode("time") end,
        Postcard = self.openFeatured, BubbleClose = self.closeBubble,
        StudySearch = function()
            self:setMode("wall")
            search:setFocus()
        end,
        HuntBack = self.closeHunt,
        Back = self.goBack,
        PrevPage = function() self:turnTo(self.page - 1) end,
        NextPage = function() self:turnTo(self.page + 1) end,
    }) do
        control(view, name).Click = function() action(self) end
    end
    control(view, "PreviousLeaf").Click = function() self:turnTo(self.page - 1) end
    control(view, "NextLeaf").Click = function() self:turnTo(self.page + 1) end
    return self
end

function Controller:showStudy()
    self.readAloud:stop()
    self.current, self.history, self.home = nil, {}, "LibraryScroll"
    self:setMode("study")
    if self.query ~= "" then self:clearQuery() end
    if self.category then self:setCategory(nil) end
    if control(self.view, "Search"):isFocused() then control(self.view, "StudySearch"):setFocus() end
end

function Controller:clearQuery()
    control(self.view, "Search"):send("Input.Clear")
    self:filter("")
end

-- Reader --------------------------------------------------------------------

-- Each question takes one spread per paragraph. Its opening illustration
-- can sit on either side of the text. The first spread of a question
-- carries its picture, the last one its extras and the way onward. Swiping
-- sideways or tapping a page's outer margin turns it; bookmarks on the
-- book's edge jump between questions.

-- Numbered spots sit on a picture at fractions of its size. One grid holds
-- them all, because a full-size layer per spot would take the taps meant for
-- the spots under it. Each distinct x gets a zero-width column and each
-- distinct y a zero-height row, with flexible tracks between them carrying
-- the fractions; a spot hangs centred on its crossing, so spots may sit as
-- close together as the picture needs.
local SPOT = 44

local function tracks(spots, axis)
    local values, seen = {}, {}
    for _, spot in ipairs(spots) do
        if not seen[spot[axis]] then
            seen[spot[axis]] = true
            values[#values + 1] = spot[axis]
        end
    end
    table.sort(values)
    local parts, rank, last = {}, {}, 0
    for position, value in ipairs(values) do
        parts[#parts + 1] = string.format("%.4ffr 0px", value - last)
        rank[value], last = position, value
    end
    parts[#parts + 1] = string.format("%.4ffr", 1 - last)
    return table.concat(parts, " "), rank, #values * 2 + 1
end

function Controller:addSpots(spread, spots)
    local columns, column, width = tracks(spots, 1)
    local rows, row = tracks(spots, 2)
    local cells, lastCell = {}, 0
    for i, spot in ipairs(spots) do
        local cell = (row[spot[2]] * 2 - 1) * width + column[spot[1]] * 2
        cells[cell], lastCell = i, math.max(lastCell, cell)
    end
    local layer = ui.Grid { Name = "Spots", Columns = columns, Rows = rows }
    local note = control(spread, "SpotNote")
    local prompt = control(spread, "SpotPrompt")
    control(spread, "Explore").Visible = true
    prompt.Visible = true
    prompt.Text = "Tap the numbers to explore the picture."
    local buttons = {}
    for cell = 1, lastCell do
        local i = cells[cell]
        if not i then layer:addChild(ui.Node2D {}) else
            local button = prefab("Spot")
            button.MarginLeft, button.MarginTop = -SPOT / 2, -SPOT / 2
            button.Name = "Spot" .. i
            control(button, "Mark").Text = tostring(i)
            button.Click = function()
                for n, other in ipairs(buttons) do control(other, "Mark").StateClasses = n == i and "spot-on" or "" end
                control(note, "SpotTitle").Text = i .. "  " .. spots[i][3]
                control(note, "SpotText").Text = spots[i][4]
                note.Visible, prompt.Visible = true, false
            end
            buttons[i] = button
            layer:addChild(button)
        end
    end
    control(spread, "Picture"):addChild(layer)
end

-- Use the same normalized image coordinates as numbered spots. A leader
-- begins on the feature, leaving the red label clear of the silhouette.
local function addSpecimen(spread, image)
    local plate = prefab("Specimen")
    control(plate, "Portrait").Src = image.path
    local caption = prefab("SpecimenNote")
    caption.Text = image.caption
    control(spread, "TextPage"):addChild(caption)
    local description = control(plate, "Description")
    local prompt = "Tap a red label to look closer."
    description.Text = prompt
    local leaders = control(plate, "Leaders")
    local points = image.spots or {}
    local active
    leaders.Rows = tracks(points, 2)
    for i, point in ipairs(points) do
        leaders:addChild(ui.Node2D {})
        local row = prefab("Leader")
        local x = point[1] * 0.72
        row.Columns = string.format("%.4ffr %.4ffr", x, 1 - x)
        local button = control(row, "Label")
        button.Name, button.Text = "Feature" .. i, point[3]
        button.Click = function()
            if active then active.StateClasses = "" end
            active = active ~= button and button or nil
            if active then active.StateClasses = "selected" end
            description.Text = active and point[4] or prompt
        end
        leaders:addChild(row)
    end
    control(spread, "SidePage"):addChild(plate)
end

local function addSequence(spread, image)
    local panel = prefab("Sequence")
    control(panel, "Caption").Text = image.caption
    control(panel, "Animal").Src = image.path
    local detail = prefab("Detail")
    control(spread, "TextPage"):addChild(detail)
    local stages = control(panel, "Stages")
    stages.Columns = string.rep("1fr", #image.stages, " ")
    local buttons = {}
    local function selectStage(i)
        local stage = image.stages[i]
        for n, other in ipairs(buttons) do other.StateClasses = i == n and "selected" or "" end
        control(detail, "Enlargement").Src = stage.path
        control(detail, "StageTitle").Text = stage.label
        control(detail, "StageDetail").Text = stage.detail
    end
    for i, stage in ipairs(image.stages) do
        local button = prefab("Stage")
        button.Name = "Stage" .. i
        control(button, "StageImage").Src = stage.path
        control(button, "StageName").Text = stage.label
        button.Click = function() selectStage(i) end
        stages:addChild(button)
        buttons[i] = button
    end
    selectStage(1)
    local left = control(spread, "LeadingMedia")
    left.Visible, control(spread, "SidePage").Visible = true, false
    left:addChild(panel)
end

function Controller:buildSections(article)
    local book = control(self.view, "Sections")
    clear(book)
    self.spreads, self.firstSpread, self.blockSpread = {}, {}, {}
    local blocks = {}
    for i, entry in ipairs(article.sections) do
        local pages = #entry - 1
        self.firstSpread[i] = #self.spreads + 1
        for page = 1, pages do
            local spread = prefab("Spread")
            local index = #self.spreads + 1
            spread.Name = "Spread" .. index
            control(spread, "Kicker").Text = string.format("QUESTION %d OF %d  ·  PAGE %d OF %d", i, #article.sections, page, pages)
            local title, running = control(spread, "Title"), control(spread, "Running")
            if page == 1 then
                title.Text = entry[1]
                blocks[#blocks + 1], self.blockSpread[title] = title, index
            else
                title.Visible, running.Visible, running.Text = false, true, entry[1]
            end
            local paragraph = prefab("Paragraph")
            paragraph.Text = entry[page + 1]
            -- Keep recorded blocks intact so word offsets match their audio.
            if page == 1 and entry.image and entry.image.layout and not recordings[article.id] then
                local initial = control(spread, "Initial")
                local nextByte = utf8.offset(paragraph.Text, 2)
                initial.Text, initial.Visible = paragraph.Text:sub(1, nextByte - 1), true
                paragraph.Text = paragraph.Text:sub(nextByte)
                paragraph.StyleClass = "answer indented"
            end
            control(spread, "Paragraphs"):addChild(paragraph)
            blocks[#blocks + 1], self.blockSpread[paragraph] = paragraph, index
            if page == 1 then self:addPicture(spread, entry.image or article.image) end
            if page == pages then self:addExtras(spread, article, i) end
            book:addChild(spread)
            self.spreads[index] = { node = spread, section = i, page = page, pages = pages }
        end
    end
    self.readAloud:setTrack(article.id, blocks)
    self:buildSteps(article)
end

function Controller:addPicture(spread, image)
    if not image then return end
    if image.layout == "specimen" then return addSpecimen(spread, image) end
    if image.layout == "sequence" then return addSequence(spread, image) end
    control(spread, "SectionImage").Src = image.path
    control(spread, "SectionCaption").Text = image.caption
    control(spread, "SectionMedia").Visible = true
    if image.spots then self:addSpots(spread, image.spots) end
end

-- The last spread of a question closes it: the surprising fact, something to
-- try, a related article, and the next question or the way home.
function Controller:addExtras(spread, article, n)
    local entry = article.sections[n]
    for name, text in pairs({ Wow = entry.wow, Try = entry.try }) do
        control(spread, name .. "Text").Text = text
        control(spread, name).Visible = true
    end
    local related = n == #article.sections and byID[article.related]
    if related then
        local link = control(spread, "Related")
        control(link, "RelatedText").Text = related.question
        link.Click = function() self:openArticle(related.id) end
        link.Visible = true
    end
    local onward, following = control(spread, "NextUp"), article.sections[n + 1]
    if following then
        control(onward, "NextUpText").Text = following[1]
        onward.Click = function() self:turnTo(self.firstSpread[n + 1]) end
    else
        control(onward, "NextUpTag").Text = "THE END"
        control(onward, "NextUpText").Text = "Back to the library"
        onward.Click = function() self:goBack() end
    end
    onward.Visible = true
end

local TAB, TAB_REACH = 44, 12

function Controller:buildSteps(article)
    local steps = control(self.view, "Steps")
    clear(steps)
    self.steps = {}
    for i in ipairs(article.sections) do
        local step = prefab("Step")
        step.Name = "Step" .. i
        control(step, "Label").Text = tostring(i)
        step.Click = function() self:turnTo(self.firstSpread[i]) end
        steps:addChild(step)
        self.steps[i] = step
    end
    self.page, self.currentSection = nil, nil
end

-- Show one spread: light its bookmark and draw a dot per spread of its
-- question.
function Controller:setPage(n)
    n = math.max(1, math.min(#self.spreads, n))
    if n == self.page then return end
    for i, spread in ipairs(self.spreads) do spread.node.Visible = i == n end
    self.page = n
    local spread = self.spreads[n]
    spread.node.ContentOffset = { X = 0, Y = 0 }
    self.currentSection = spread.section
    -- The current bookmark is stuck onto the page: it reaches over the book's
    -- edge and loses the shade the book casts on the others.
    for i, step in ipairs(self.steps) do
        local on = i == spread.section
        step.StateClasses = on and "tab-on" or (i < spread.section and "tab-done" or "")
        step.Width, step.MarginLeft = on and TAB + TAB_REACH or TAB, on and -TAB_REACH or 0
        control(step, "Label").StateClasses = step.StateClasses ~= "" and "tab-label-" .. step.StateClasses:sub(5) or ""
        control(step, "Shade").Visible = not on
    end
    local dots = control(self.view, "Dots")
    clear(dots)
    for page = 1, spread.pages do
        local on = page == spread.page
        local dot = ui.Node2D { Name = "Dot" .. page, Width = on and 28 or 10, Height = 10, IgnoreHitTest = true }
        dot.StyleClass = on and "dot dot-on" or "dot"
        dots:addChild(dot)
    end
    control(self.view, "PrevPage").Visible = n > 1
    control(self.view, "NextPage").Visible = n < #self.spreads
    control(self.view, "PreviousLeaf").Visible = n > 1
    control(self.view, "NextLeaf").Visible = n < #self.spreads
    -- Reaching the last spread means the whole article has been read.
    if n == #self.spreads then self.passport:add(self.current.id) end
end

-- A sideways swipe across the book turns the page, like a tap on a page's
-- margin. A press becomes a swipe once it has moved far enough and mostly
-- sideways; from then on the book's content is hidden from hit testing, so
-- letting go is not also a tap on whatever lies under the finger.
local SWIPE_START, SWIPE = 12, 48

function Controller:watchSwipes()
    local view = self.view
    local book = control(view, "Book")
    local press, swiping
    local function shield(on)
        for _, name in ipairs({ "Sections", "PrevPage", "NextPage" }) do control(view, name).IgnoreHitTest = on end
    end
    book.LeftButtonDown = function(_, at)
        -- A swipe let go outside the book never ended here: end it now.
        if swiping then shield(false) end
        press, swiping = { x = at.x, y = at.y, dx = 0 }, false
        return false
    end
    book.LeftButtonDragged = function(_, at)
        if not press then return false end
        local dx, dy = at.x - press.x, at.y - press.y
        if not swiping then
            if math.abs(dx) < SWIPE_START or math.abs(dx) < math.abs(dy) * 1.5 then return false end
            swiping = true
            shield(true)
        end
        press.dx = dx
        return true
    end
    book.LeftButtonUp = function()
        local dx = press and press.dx or 0
        local was = swiping
        press, swiping = nil, false
        if not was then return false end
        shield(false)
        if math.abs(dx) >= SWIPE then self:turnTo(self.page + (dx < 0 and 1 or -1)) end
        return true
    end
end

-- A page turned by hand stops the narration; the narration turns pages
-- itself through follow.
function Controller:turnTo(n)
    self.readAloud:stop()
    self:setPage(n)
end

-- Keep a narrated block in view: open its spread, and on a spread taller
-- than the book scroll just enough to show it.
function Controller:follow(block)
    local n = self.blockSpread and self.blockSpread[block]
    if not n then return end
    self:setPage(n)
    local scroll, top, node = self.spreads[n].node, 0, block
    while node ~= scroll do top, node = top + node.ActualY, node.parent end
    local offset = scroll.ContentOffset.Y
    local first, last = 20, scroll.ActualHeight - 20
    local target = offset
    if top + offset < first then
        target = first - top
    elseif top + offset + block.ActualHeight > last then
        target = math.max(first - top, last - top - block.ActualHeight)
    end
    target = math.max(math.min(0, scroll.ActualHeight - scroll.ScrollHeight), math.min(0, target))
    if target ~= offset then scroll.ContentOffset = { X = 0, Y = target } end
end

-- The reader covers whichever screen it was opened from: the library or the
-- hunt.
function Controller:setReaderVisible(visible)
    local library = not visible and self.home == "LibraryScroll"
    control(self.view, "LibraryScroll").Visible = library and self.mode ~= "study"
    control(self.view, "Study").Visible = library and self.mode == "study"
    control(self.view, "Hunt").Visible = not visible and self.home == "Hunt"
    control(self.view, "Reader").Visible = visible
    if not visible and self.home == "Hunt" then
        if control(self.view, "HuntCard").Visible then self.hunt:show() else self.hunt:refreshPassport() end
    end
end

function Controller:openHunt(destination)
    control(self.view, "HuntTitle").Text = destination == "passport" and "My Passport" or "Question Hunt"
    control(self.view, "HuntCard").Visible = destination ~= "passport"
    self.study:closeDrawer(true)
    self:closeBubble()
    self.home = "Hunt"
    self:setReaderVisible(false)
end

function Controller:closeHunt()
    self.home = "LibraryScroll"
    self:setReaderVisible(false)
end

function Controller:showArticle()
    local state, view = self.current, self.view
    local article = byID[state.id]
    local breadcrumb = article.category
    if article.subject and article.subject ~= article.category then
        breadcrumb = breadcrumb .. "  ·  " .. article.subject
    end
    control(view, "ArticleIcon").Source = "encarta/Icons/" .. slug(article.category) .. ".svg"
    control(view, "ArticleCategory").Text = breadcrumb:upper()
    control(view, "ArticleTitle").Text = article.title
    self:buildSections(article)
    self:setReaderVisible(true)
    self:setPage(state.page or 1)
    if control(view, "Search"):isFocused() then control(view, "Back"):setFocus() end
end

function Controller:openArticle(id)
    self.study:closeDrawer(true)
    self:closeBubble()
    if self.current then
        self.current.page = self.page
        table.insert(self.history, self.current)
    end
    self.current = { id = id }
    self:showArticle()
end

function Controller:openFeatured()
    self:openArticle(FEATURED)
end

function Controller:goBack()
    self.readAloud:stop()
    self.current = table.remove(self.history)
    if self.current then
        self:showArticle()
    else
        self:setReaderVisible(false)
    end
end

return Controller
