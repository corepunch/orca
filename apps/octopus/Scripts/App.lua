local ui = require "orca.UIKit"
local orca = require "orca"
local Application = require "orca.core.application"
local Octopus = require "Octopus/api/octopus"
local system = require "orca.system"
local renderer = require "orca.renderer"
local C = require "Octopus/views/components"
local Shell = require "Octopus/views/shell"
local Home = require "Octopus/views/home"
local Thread = require "Octopus/views/thread"
local People = require "Octopus/views/people"
local Compose = require "Octopus/views/compose"
local Identity = require "Octopus/views/identity"
local Safety = require "Octopus/views/safety"
local PageTransition = require "orca.UIKit.PageTransition"
local data = require "orca.data"
local Visibility = require "orca.data.visibility"
local OctopusProvider = require "Octopus/providers/octopus"
local colors = C.colors


local App = Application:extend {
    layout = function(self, ctx) return ctx.slots.inner end,

    __init = function(self, options)
        Application.__init(self)
        options = options or {}
        local Locales = require "Octopus/Locales"
        self.i18n = Locales.new(options.language)
        local config = require "Octopus/Scripts/config"
        local backend = config.backend or "appwrite"
        local cache
        if backend == "appwrite" and not options.client then
            cache = require("Octopus/Scripts/cache").new {
                namespace = table.concat({ config.endpoint, config.projectId, config.databaseId, config.bucketId,
                    config.feedCollectionId or "posts" }, "|"),
            }
            local store
            store, self.restoreError = require("AppwriteAuth/session_store").new(config, "octopus-session")
            config = setmetatable({ cache = cache, sessionStore = store,
                schedule = function(fn) orca.async(fn) end }, { __index = config })
            self.restorePending = store ~= nil
        end
        if options.client then self.client = options.client
        elseif backend == "appwrite" then self.client, self.configurationError = Octopus.appwrite(config)
        elseif backend == "mock" then self.client = Octopus.mock()
        else self.configurationError = { message = "Choose OCTOPUS_BACKEND=appwrite or mock." } end
        self.client = Locales.client(self.client, self.i18n)
        self.clock = self.client and self.client.clock or os.time
        self.media = options.media or require("Octopus/Scripts/media").new { cache = cache }
        self.publicCache = cache
        self.remote = self.client ~= nil and self.client.mode ~= "mock"
        if self.client and not options.client and backend == "appwrite" then
            self.emailSignIn = true
            if PLATFORM == "ios" and (config.appleSignIn or config.googleSignIn) then
                self.signin = require("AppwriteAuth/browser").new(self, {
                    name = "OctopusSignIn", callbackOnly = true, completeLink = self.client.completeProviderSignIn,
                })
                if self.signin and self.signin.supported then
                    self.appleSignIn, self.googleSignIn = config.appleSignIn, config.googleSignIn
                end
            end
        end
        self:resetSessionViews()
    end,

    -- Everything tied to the reader. Guests and each signed-in account get a
    -- fresh shell, timelines and drafts.
    resetSessionViews = function(self)
        self.sessionEpoch = (self.sessionEpoch or 0) + 1
        -- Each reader (a guest or an account) gets its own records.
        self:eachScope(function(scope) scope:dispose() end)
        self.reader, self.scope, self.transientScope, self.searchScope, self.meScope = nil, nil, nil, nil, nil
        self.composeScope = nil
        self.visibility = Visibility.new()
        if self.media and self.media.clear then self.media:clear() end
        -- Persist only public guest images; authenticated media stays temporary.
        if self.media then
            if self.client and self.client:getSession() then self.media.cache = nil
            else self.media.cache = self.publicCache end
        end
        self.shell, self.status, self.statusBar, self.pivot = nil, nil, nil, nil
        self.searchState, self.commentDrafts = { query = "" }, {}
        self.thread, self.profileView = nil, nil
        -- Readers start on their own timeline; guests on discover.
        self.feed = self.client and self.client:getSession() and "home" or "discover"
    end,

    -- One provider and store per reader (a guest or an account): every page
    -- scope shares them, so a post or person has one record across pages.
    readerData = function(self)
        local session = self.client:getSession()
        local user = session and session.user.id or "guest"
        if self.reader and self.reader.epoch == self.sessionEpoch then
            if self.reader.user == user then return self.reader end
            -- The session changed underneath the views: start them over.
            self:resetSessionViews()
        end
        local epoch = self.sessionEpoch
        local function valid()
            local active = self.client:getSession()
            return self.sessionEpoch == epoch and (active and active.user.id or "guest") == user
        end
        local provider = OctopusProvider.new {
            client = self.client, i18n = self.i18n, media = self.media, now = function() return self.clock() end,
            openPost = function(post) self:openPost(post) end,
            openProfile = function(id, name) self:openProfile(id, name) end,
            openTag = function(tag) self:openTag(tag) end,
            requireSession = function(reason) return self:requireSession(reason) end,
            notice = function(text, isError) self:notice(text, isError) end,
            selectFeed = function(name) Home.select(self, name) end,
            feedOrder = function() return self.feedOrder end,
            signIn = function(route) self.authReturn = route; self:show("/auth") end,
            signUp = function(route) self.authReturn = route; self:show("/auth/signup") end,
            invalidateFeeds = function(names) self:invalidateFeeds(names) end,
            blocksChanged = function(origin)
                if not valid() then return end
                self:invalidate()
                -- The block list may have been reopened while the write was pending.
                self:eachScope(function(scope)
                    local blocks = scope ~= origin and scope:member("Blocks")
                    if blocks then blocks:invalidate() end
                end)
            end,
            repaint = function() self:repaint() end,
            readerId = function() return session and session.user.id end,
            -- The full post replaces a feed excerpt as the page's current post.
            postLoaded = function(post)
                if self.thread and self.thread.post.id == post.id then self.thread.post, self.post = post, post end
            end,
            commentSent = function(postId)
                self.commentDrafts[postId] = nil
                self:invalidateFeeds()
            end,
            postDeleted = function()
                self:invalidate()
                self.post = nil
                self:goBack(self.postReturn and self.postReturn ~= "/post" and self.postReturn or "/")
            end,
            focusComment = function()
                local input = self.thread and self.thread.input
                if input then input:setFocus() end
            end,
            -- A publish whose draft is showing and fully sent opens the post.
            published = function(post, info)
                self:invalidate()
                if not info.visible or self.currentRoute ~= "/write" then return end
                if info.cleared then
                    self.post, self.postReturn = post, "/"
                    self:show("/post", "Forward")
                else self:notice("Published. Your newer edits are kept.") end
            end,
            avatarChanged = function(userId) self:avatarChanged(userId) end,
            signOut = function() self:signOut() end,
            report = function(target) Safety.open(self, target) end,
            open = function(route)
                if route == "/rules" or route == "/privacy" then return Safety.openDocument(self, route) end
                self:show(route, "Forward")
            end,
            finishPicture = function()
                local route = self.pictureReturn or "/"
                self.pictureReturn = nil
                self:show(route)
            end,
            copyLink = function(url)
                system.set_clipboard(url)
                self:notice(self.i18n:t("Link copied: %{url}", { url = url }))
            end,
        }
        local store = data.Store.new { schema = data.schema("Octopus/Data/Octopus.Schema.xml"),
            scope = "octopus:" .. user, computed = provider.computed }
        self.reader = { epoch = epoch, user = user, valid = valid, provider = provider, store = store,
            record = store:put("OctopusReader", { id = user, signedIn = session ~= nil }),
            scopes = setmetatable({}, { __mode = "k" }) }
        return self.reader
    end,

    -- A data scope for a page, over the reader's store. Results for a
    -- previous reader never apply.
    octopusScope = function(self, declaration)
        local reader = self:readerData()
        local host = data.Scope.defaultHost()
        host.run = function(fn) self:task(fn) end
        host.report = function(err) io.stderr:write("octopus: " .. tostring(err) .. "\n") end
        local scope = data.scope(declaration, { provider = reader.provider, store = reader.store, host = host,
            valid = reader.valid })
        scope:expose("Reader", reader.record)
        reader.scopes[scope] = true
        return scope
    end,

    -- The timelines (Data/Feeds.xml), retained with the home tab.
    feedsScope = function(self)
        if self.scope and not self.scope.disposed then return self.scope end
        self.scope = self:octopusScope("Octopus/Data/Feeds.xml")
        self.provider = self:readerData().provider
        for name, feed in pairs { Home = "home", Connect = "connect", Discover = "discover" } do
            self.scope:member(name):listen(function(query) self:feedStatus(feed, query) end)
        end
        return self.scope
    end,

    -- Pushed pages (a profile, later a post) get a scope that ends with the
    -- page; tabs keep theirs while retained.
    pageScope = function(self, declaration)
        if self.transientScope then self.transientScope:dispose() end
        self.transientScope = self:octopusScope(declaration)
        return self.transientScope
    end,

    -- A new profile photo: every scope's records reload it.
    avatarChanged = function(self, userId)
        self:eachScope(function(scope)
            local avatars = scope:member("Avatars")
            if avatars then avatars:invalidate(userId) end
        end)
    end,

    -- Every live scope of this reader, for changes that cross pages.
    eachScope = function(self, fn)
        for scope in pairs(self.reader and self.reader.scopes or {}) do
            if not scope.disposed then fn(scope) end
        end
    end,

    -- The home page's status line follows the selected feed's last request.
    feedStatus = function(self, feed, query)
        if self.currentRoute ~= "/" or self.feed ~= feed or query.mode ~= nil then return end
        if query.error then self:notice(query.error.message, true)
        elseif query.loaded then self:notice(self.remote and "" or "Offline mock · posts stay in this session") end
    end,

    -- A post changed elsewhere (a comment, a publish): reload feeds that
    -- loaded; others load fresh on their next visit.
    invalidateFeeds = function(self, names)
        self:eachScope(function(scope)
            for _, name in ipairs(names or { "Home", "Discover", "Connect", "Suggestions", "ProfilePosts", "SearchPosts" }) do
                local query = scope:member(name)
                if query and query.loaded then query:invalidate() end
            end
        end)
    end,

    -- Run work that may wait on the network in an ORCA coroutine.
    task = function(self, fn)
        local session, navigation = self.sessionEpoch, self.navigationEpoch
        orca.async(function()
            local ok, err = pcall(fn)
            if not ok then
                io.stderr:write("octopus: " .. tostring(err) .. "\n")
                if self.sessionEpoch == session and self.navigationEpoch == navigation then
                    self:notice("Something went wrong. Please try again.", true)
                end
            end
            self:repaint()
        end)
    end,

    repaint = function(self)
        if self.screen then pcall(function() self.screen:post("Window.Paint", renderer.getSize()) end) end
    end,

    afterPaint = function(self)
        if self.restorePending and not self.restoreStarted and self.client then self:restoreLogin() end
        if self.visibility then self.visibility:update() end
        Home.loadVisible(self)
    end,

    frame = function(self, content, tab)
        if tab then
            if not self.shell then
                local menu = { { "AppBarRefresh", self.i18n:t("refresh"), function() self:refresh() end } }
                if self.client and self.client:getSession() then
                    menu[#menu + 1] = { "AppBarSignOut", self.i18n:t("sign out"), function() self:signOut() end }
                else
                    menu[#menu + 1] = { "AppBarSignIn", self.i18n:t("sign in"), function() self:show("/auth") end }
                    menu[#menu + 1] = { "AppBarSignUp", self.i18n:t("create account"), function() self:show("/auth/signup") end }
                end
                self.shell = Shell.new(self:frame(), function(route) self:show(route) end, menu, self.i18n)
            end
            local screen = self.shell:show(tab, content)
            self.i18n:apply(screen)
            return screen
        end
        local screen = ui.Screen {
            Width = 390, Height = 844, ResizeMode = (PLATFORM == "ios" or PLATFORM == "android") and "CanResize" or "NoResize",
            ClearColor = colors.background, StyleSheet = "Octopus/Styles/octopus.css",
            class = "octopus-" .. colors.appearance .. colors.lookClass,
        }
        if content then screen:addChild(content); self.i18n:apply(screen) end
        return screen
    end,

    -- Show a root page whose content is rebuilt from state on each visit.
    tab = function(self, key, content)
        if self.shell and self.shell:has(key) then
            local screen = self.shell:replace(key, content)
            self.i18n:apply(screen)
            return screen
        end
        return self:frame(content, key)
    end,

    -- `direction` navigates as on Windows Phone: "Forward" going into a
    -- post or profile, "Backward" coming back out. The page in view goes out
    -- first and the next page comes in once it has gone.
    show = function(self, route, direction)
        local request = {}
        self.pendingShow = request
        local leaving = PageTransition.leave(self.screen, direction, function()
            if self.pendingShow == request then self:navigate(route, direction) end
        end)
        if not leaving then return self:navigate(route, direction) end
    end,

    navigate = function(self, route, direction)
        -- Pages with inputs keep their drafts when you navigate away.
        local leaving = self.leaving
        self.leaving = nil
        if leaving then leaving() end
        -- A pushed page's scope ends with it; late results cannot reach it.
        if self.transientScope then self.transientScope:dispose(); self.transientScope = nil end
        self.navigationEpoch = (self.navigationEpoch or 0) + 1
        local epoch = self.navigationEpoch
        local controller = self:dispatch(route or "/")
        if self.navigationEpoch ~= epoch then return end
        local result = self:activate_controller(controller)
        if result then PageTransition.enter(self.screen, direction) end
        return result
    end,

    goBack = function(self, route) return self:show(route, "Backward") end,

    -- A page's status line. Where it has its own strip (self.statusBar), the
    -- strip only shows while there is something to say.
    notice = function(self, text, isError)
        if self.status then
            self.status:setTextContent(self.i18n:t(text or ""))
            self.status.Foreground = isError and colors.error or colors.dim
        end
        if self.statusBar then self.statusBar.Visible = (text or "") ~= "" end
    end,

    -- Guests can read everything; writing asks them to sign in and come back.
    requireSession = function(self, reason)
        if self.client and self.client:getSession() then return true end
        self.authReason, self.authReturn = self.i18n:t(reason), self.currentRoute
        self:show("/auth")
        return false
    end,

    openPost = function(self, post)
        self.post, self.postReturn = post, self.currentRoute
        self:show("/post", "Forward")
    end,

    openProfile = function(self, userId, name)
        if self.client:getSession() and userId == self.client:currentUserId() then return self:show("/me") end
        self.profileId, self.profileName = userId, name
        self.profileReturn = self.currentRoute ~= "/user" and self.currentRoute or self.profileReturn
        self:show("/user", "Forward")
    end,

    openTag = function(self, tag)
        self.searchState.query, self.searchState.results = "#" .. tag, nil
        self:show("/search")
    end,

    -- Drop cached timelines and pages so the next visit reloads them.
    invalidate = function(self)
        self.searchState.results = nil
        self:invalidateFeeds()
        -- Home and Write are bound to their scopes; other root pages rebuild.
        if self.shell then
            for _, page in ipairs(Shell.pages) do
                if page.key ~= "Home" and page.key ~= "Write" then C.clear(self.shell.pages[page.key]) end
            end
        end
    end,

    refresh = function(self)
        local route = self.currentRoute or "/"
        if route == "/" then Home.load(self, self.feed); return end
        if route == "/me" or route == "/user" then People.refresh(self); return end
        if route == "/search" then People.runSearch(self); return end
        self:invalidate()
        self:show(route)
    end,

    signedIn = function(self)
        local route = self.authReturn
        if not route or route:match("^/auth") then route = "/" end
        self.authDraft, self.authReturn = nil, nil
        self:resetSessionViews()
        if People.assignRandom(self) then
            self.pictureReturn = route
            return self:show("/auth/picture")
        end
        self:show(route)
    end,

    restoreLogin = function(self)
        self.restoreStarted = true
        self:task(function()
            local session, err = self.client:restoreSession()
            self.restorePending = false
            self.restoreError = not session and err and err.status ~= 401 and err.status ~= 403 and err or nil
            if not self.restoreError then self:resetSessionViews() end
            self:navigate("/")
        end)
    end,

    signOut = function(self)
        self:task(function()
            if self.signin then self.signin.pending = nil end
            local ok, err = self.client:signOut()
            self:resetSessionViews()
            if not ok and err.code == "session_storage" then
                self.logoutError = err
                self:navigate("/")
                return
            end
            self.logoutError = nil
            self:show("/")
            if not ok then self:notice(self.i18n:t("Signed out on this device. %{error}", { error = err.message }), true) end
        end)
    end,

    -- Home --------------------------------------------------------------------

    selectFeed = function(self, name) Home.select(self, name) end,

    home = function(self)
        if not self.client then
            return self:frame(C.page(self.i18n:t("connect"), C.stack({ Spacing = 16 }, {
                C.text(self.i18n:t(self.configurationError.message), { WordWrap = true, Foreground = colors.error }),
                C.text(self.i18n:t("Check APPWRITE_ENDPOINT and APPWRITE_PROJECT_ID, then restart."), { WordWrap = true }),
            })))
        end
        if self.restorePending or self.restoreError or self.logoutError then
            local error = self.logoutError or self.restoreError
            local body = C.stack({ Spacing = 16 }, {
                C.text(self.i18n:t(error and error.message or "Restoring your session…"), { WordWrap = true }),
            })
            if error then
                body:addChild(C.button(self.i18n:t("Retry"), function()
                    if self.logoutError then return self:signOut() end
                    if self.restorePending then return end
                    self.restorePending, self.restoreError = true, nil
                    self:restoreLogin()
                end))
            end
            return self:frame(C.page(self.i18n:t("sign in"), body))
        end
        return Home.page(self)
    end,

    ["/"] = function(self) self.currentRoute = "/"; return self:home() end,
    ["/post"] = function(self) self.currentRoute = "/post"; return Thread.page(self) end,
    ["/user"] = function(self) self.currentRoute = "/user"; return People.profile(self) end,
    ["/me"] = function(self) self.currentRoute = "/me"; return People.me(self) end,
    ["/search"] = function(self) self.currentRoute = "/search"; return People.search(self) end,
    ["/write"] = function(self) self.currentRoute = "/write"; return Compose.page(self) end,
    ["/report"] = function(self) self.currentRoute = "/report"; return Safety.report(self) end,
    ["/blocked"] = function(self) self.currentRoute = "/blocked"; return Safety.blocked(self) end,
    ["/rules"] = function(self) self.currentRoute = "/rules"; return Safety.rules(self) end,
    ["/privacy"] = function(self) self.currentRoute = "/privacy"; return Safety.privacy(self) end,
    ["/delete-account"] = function(self) self.currentRoute = "/delete-account"; return Safety.deleteAccount(self) end,
    ["/auth"] = function(self) self.currentRoute = "/auth"; return Identity.auth(self, "signin") end,
    ["/auth/options"] = function(self) self.currentRoute = "/auth/options"; return Identity.options(self) end,
    ["/auth/code"] = function(self) self.currentRoute = "/auth/code"; return Identity.code(self) end,
    ["/auth/signup"] = function(self) self.currentRoute = "/auth/signup"; return Identity.auth(self, "signup") end,
    ["/auth/picture"] = function(self) self.currentRoute = "/auth/picture"; return People.picture(self) end,

    updateAppearance = function(self)
        -- Keep active forms and in-flight submissions intact. Chrome is
        -- scoped to this palette, so deferring cannot create a mixed theme.
        local route = self.currentRoute
        if route and route:match("^/auth") then return false end
        if (route == "/me" or route == "/write") and self.client and self.client:getSession() then return false end
        local thread = route == "/post" and self.thread
        if thread and Thread.busy(thread) then return false end
        if not colors.refresh() then return false end
        -- Rebuild retained pages too; navigation captures input drafts and
        -- invalidates pending view work without replacing the client/session.
        self.pendingShow = nil
        PageTransition.enter(self.screen)
        self.shell = nil
        self:navigate(route or "/")
        return true
    end,

    run = function(self)
        if self.signin then self.signin:activate() end
        self.screen:post("Window.Paint", renderer.getSize())
        for message in system.getMessage do
            if message:is("Window.Closed") then
                if self.signin then self.signin:suspend() end
                return
            end
            if self.signin and message:is("Window.Activated") then self:task(function() self.signin:poll() end) end
            if message:is("Window.Paint") then self:updateAppearance() end
            local ok, result = pcall(system.dispatchMessage, self.screen, message)
            if not ok then io.stderr:write(tostring(result) .. "\n")
            elseif result and not message:is("Window.Paint") then self.screen:post("Window.Paint", renderer.getSize()) end
            if ok and message:is("Window.Paint") then self:afterPaint() end
            system.translateMessage(message)
        end
    end,
}

return App
