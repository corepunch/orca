local I18n = require "Chat/Scripts/i18n"
local function t(key, params) return I18n:t(key, params) end
local ui = require "orca.UIKit"
local Footer = require "orca.UIKit.Footer"
local Application = require "orca.core.application"
local Chat = require "api.chat"
local Models = require "Chat/Scripts/models"
local system = require "orca.system"
local renderer = require "orca.renderer"
local C = require "Chat/views/components"
local Shell = require "Chat/views/shell"
local Identity = require "Chat/views/identity"
local ProfileAvatar = require "Chat/views/profile_avatar"
local Conversations = require "Chat/views/conversations"
local PhotoViewer = require "Chat/views/photo_viewer"
local Diagnostics = require "Chat/Scripts/diagnostics"
local async = require "orca.core.async"
local orca = require "orca"
local AvatarLoader = require "orca.UIKit.AvatarLoader"
local PageTransition = require "orca.UIKit.PageTransition"
local data = require "orca.data"
local Visibility = require "orca.data.visibility"
local Scroll = require "orca.data.scroll"
local Routes = require "orca.data.routes"
local filesystem = require "orca.filesystem"
local ChatProvider = require "Chat/providers/chat"
local Social = require "Chat/views/social"
local colors = C.colors
local auto = 0/0

local function updatePhotoDraft(composer, photos)
    local count, bytes = #(photos or {}), 0
    for _, photo in ipairs(photos or {}) do bytes = bytes + #photo.jpeg end
    composer.draft.HasPhoto = count > 0
    composer.draft.PhotoLabel = count > 0 and t("photos.ready", { count = count, kb = math.ceil(bytes / 1000) }) or ""
end

local App = Application:extend {
    layout = function(self, ctx) return ctx.slots.inner end,

    __init = function(self, options)
        Application.__init(self)
        self.diagnostics = Diagnostics.new(self)
        options = options or {}
        self.postsOptions = options.posts
        I18n:setLanguage(options.language)
        self.localization = I18n
        local config = require "Chat/Scripts/config"
        local backend = config.backend or "appwrite"
        if options.client then self.client = options.client
        elseif backend == "appwrite" then
            local settings = {}
            for key, value in pairs(config) do settings[key] = value end
            settings.sessionStore, self.configurationError = require("Chat/Scripts/session_store").new(config)
            if not self.configurationError then
                settings.pushStore = require("Chat/Scripts/push_store").new(config)
            end
            if not self.configurationError then
                self.client, self.configurationError = Chat.appwrite(settings)
                self.restorePending = self.client ~= nil and settings.sessionStore ~= nil
            end
        elseif backend == "mock" then self.client = Chat.mock()
        else self.configurationError = { message = t("Choose CHAT_BACKEND=appwrite or mock.") } end
        self.media = options.media or require("Chat/Scripts/media").new()
        self.remote = self.client ~= nil and self.client.mode ~= "mock"
        if self.client then self.models = Models.new(self.client) end
        -- Data pages open by route (Data/Routes.xml); no route needs Lua of its own.
        self.routes = Routes.load("Chat/Data/Routes.xml")
        for _, route in ipairs(self.routes.list) do
            self:match(route.path, route.path, function(app) return app:openRoute(route.path) end)
        end
        self:resetSessionViews()
        if self.remote and self.client and self.client.mode == "appwrite" then
            self.push = require("Chat/Scripts/push").new(self, config, options.push)
        end
        if self.client then self.signin = require("Chat/Scripts/signin").new(self, options.signin) end
    end,

    resetSessionViews = function(self)
        if self.postsFeature then self.postsFeature:dispose(); self.postsFeature = nil end
        ProfileAvatar.close(self)
        PhotoViewer.close(self)
        -- Records belong to one account: the next session gets a new store.
        self:closePages()
        Conversations.dispose(self)
        if self.scope then self.scope:dispose() end
        self.scope, self.sessionData, self.visibility = nil, nil, Visibility.new()
        self.sessionEpoch = (self.sessionEpoch or 0) + 1
        if self.avatars then self.avatars:clear() end
        self.avatarPaths = {}
        self.avatars = AvatarLoader.new(self, {
            lookup = function(ids) return self.client:getAvatars(ids) end,
            fetch = function(id) return self.client:getAvatar(id) end,
            cached = function(id) return self.media.keys and self.media.keys["avatar-" .. id] end,
            store = function(bytes, id) return self.media:storePreview(bytes, "avatar-" .. id) end,
            apply = C.photo,
            schedule = function(fn) orca.async(fn) end,
            repaint = function() if self.screen then self.screen:post("Window.Paint", renderer.getSize()) end end,
        })
        if self.media and self.media.clear then self.media:clear() end
        self.shell, self.room, self.contacts, self.contactsById = nil, nil, nil, nil
        self.pivot, self.contactsPanorama, self.contactsStatus = nil, nil, nil
        self.messageList, self.composer = nil, nil
        self.status, self.homeStatus = nil, nil
        self.authDraft, self.loginIdentifier, self.loginReturnRoute = nil, nil, nil
        self.drafts, self.photoDrafts, self.readRooms, self.pinned = {}, {}, {}, { alex = true, weekend = true }
        self.newSelection, self.profileStatus, self.pendingIdentity = {}, nil, nil
        self.safetyTarget = nil
        self.settingsScreen, self.pendingPostShare = nil, nil
        self.publicAuthResume, self.meContent, self.meStatus = nil, nil, nil
        self.pictureResume = nil
    end,

    -- The signed-in account's data scope (Data/Inbox.xml): rooms, contacts,
    -- local views and avatars. Late results from another session never apply.
    dataScope = function(self)
        local session = self.client and self.client:getSession()
        if not session then return nil end
        if self.scope and not self.scope.disposed then return self.scope end
        local epoch, user = self.sessionEpoch, session.user.id
        local store
        local provider = ChatProvider.new {
            client = self.client, models = self.models, media = self.media, avatarPaths = self.avatarPaths,
            read = self.readRooms, pinned = self.pinned, remote = self.remote,
            badge = function(total) if self.push and self.sessionEpoch == epoch then self.push:setBadge(total) end end,
            openRoom = function(room) self:openRoom(room) end,
            selectedRecipient = function(id) return self.newSelection[id] ~= nil end,
            selectRecipient = function(record) if self.selectNewRecipient then self.selectNewRecipient(record) end end,
            readDeviceContacts = function()
                local contacts = Conversations.deviceContacts(self)
                if contacts and contacts.supported() then return contacts.readEmails() end
            end,
            openPerson = function(id, name) self:openPerson(id, name) end,
            openSharedPost = function(id) self:posts():openPostId(id) end,
            shareToRoom = function(room) Social.selectShareRoom(self, room) end,
            show = function(route) self:show(route) end,
            navigation = function() return self.navigationEpoch end,
            sessionLost = function()
                if self.sessionEpoch == epoch then self:resetSessionViews(); self:show("/") end
            end,
            -- The open conversation.
            room = function() return self.room end,
            contact = function(id) local record = store:get("ChatContact", id); return record and record.values end,
            attachment = function(id) return store:get("ChatAttachment", id) end,
            photoDraft = function(roomId) return self.photoDrafts[roomId] end,
            photoSent = function(roomId, photo)
                if photo and self.photoDrafts[roomId] == photo then self.photoDrafts[roomId] = nil end
            end,
            notice = function(text, isError)
                if self.threadScope or self.routeScope then self:notice(text, isError) end
            end,
            roomRenamed = function(id, name) if self.room and self.room.id == id then self.room.name = name end end,
            roomLeft = function(id)
                self:roomChanged(id, false)
                self.room, self.drafts[id], self.photoDrafts[id] = nil, nil, nil
                self.readRooms[id], self.pinned[id] = nil, nil
                self:show("/")
            end,
            focusComposer = function() if self.composer then self.composer:setFocus() end end,
            openPhoto = function(attachment) self:openPhoto(attachment) end,
            openMessageActions = function(message) self:openMessageActions(message) end,
            openSafety = function(user, message, name, back) self:openSafety(user, message, name, back) end,
            attachPhoto = function(scope) self:attachPhoto(scope) end,
            removePhoto = function(scope) self:removePhoto(scope) end,
        }
        provider.repaint = function() self:repaint() end
        local host = data.Scope.defaultHost()
        host.run = function(fn) self:load(fn) end
        host.report = function(err, stage) self:reportError(err, stage) end
        local function valid()
            local active = self.client:getSession()
            return self.sessionEpoch == epoch and active ~= nil and active.user.id == user
        end
        self.scope = data.scope("Chat/Data/Inbox.xml", { provider = provider, identity = "chat:" .. user, host = host,
            valid = valid })
        store = self.scope.store
        -- The conversation page shares the session's provider, records and host.
        self.sessionData = { provider = provider, store = store, host = host, valid = valid }
        self.scope:member("Rooms"):listen(function(query) self:inboxStatus(query) end)
        self.scope:member("Contacts"):listen(function(query)
            self.contacts, self.contactsById = {}, {}
            for _, record in ipairs(query:records()) do
                self.contacts[#self.contacts + 1] = record.raw
                self.contactsById[record.key] = record.raw
            end
        end)
        return self.scope
    end,

    -- The inbox status line reports a failed refresh; rows stay visible.
    inboxStatus = function(self, query)
        local status = self.homeStatus
        if not status or query.mode ~= nil and not query.quiet then return end
        local err = query.error
        status:setTextContent(err and t(err.message) or "")
        status.StateClasses = err and "chat-error" or ""
        status.Visible = err ~= nil
    end,

    -- A room changed elsewhere (renamed, left, pinned): update its record.
    roomChanged = function(self, id, values)
        local store = self.scope and self.scope.store
        if not store then return end
        if values == false then return store:remove("ChatRoom", id) end
        if values then values.id = id; store:put("ChatRoom", values, { partial = true }) end
        local record = store:get("ChatRoom", id)
        if record then store:refresh(record) end
    end,

    repaint = function(self)
        if self.screen then self.screen:post("Window.Paint", renderer.getSize()) end
    end,

    -- Route constructors attach their controls before any request can yield.
    load = function(self, work)
        orca.async(function()
            local ok, err = xpcall(work, Diagnostics.traceback)
            if not ok then self:reportError(err, "Loading content") end
            if self.screen then self.screen:post("Window.Paint", renderer.getSize()) end
        end)
    end,

    loadingPage = function(self, title, tab, request, render, page, retained)
        local host = ui.Node2D { Name = "LoadingContent" }
        local screen = self:frame(C.page(title, host, page), tab)
        local epoch, navigation, route = self.sessionEpoch, self.navigationEpoch, self.currentRoute
        local function current()
            return self.sessionEpoch == epoch and (tab ~= nil or retained or self.navigationEpoch == navigation)
        end
        local function load()
            while host:getFirstChild() do host:getFirstChild():removeFromParent() end
            host:addChild(ui.ActivityIndicator { Name = "ContentLoading", class = "chat-muted" })
            self:load(function()
                if not current() then return end
                local value, err = request()
                if not current() then return end
                if not self.client:getSession() then self:resetSessionViews(); self:show("/"); return end
                while host:getFirstChild() do host:getFirstChild():removeFromParent() end
                if value then
                    local status = self.status
                    host:addChild(render(value))
                    if (tab or retained) and self.currentRoute ~= route then self.status = status end
                else
                    host:addChild(C.stack({ Spacing = 16, JustifyContent = "Center" }, {
                        C.text(err and t(err.message) or t("Could not load this page."), { WordWrap = true, class = "chat-error" }),
                        C.button(t("Retry"), load, { Name = "RetryContent" }),
                    }))
                end
            end)
        end
        load()
        return screen
    end,

    avatarPhoto = function(self, tile, userId)
        if self.client and self.media then self.avatars:watch(tile, userId) end
    end,

    afterPaint = function(self)
        if self.postsFeature then self.postsFeature:afterPaint() end
        if self.visibility then self.visibility:update() end
        if self.avatars then self.avatars:loadVisible() end
    end,

    activate_controller = function(self, controller)
        self:installErrorHandler()
        local result = Application.activate_controller(self, controller)
        if self.push then self.push:activate() end
        if self.signin then self.signin:activate() end
        return result
    end,

    installErrorHandler = function(self)
        async.set_error_handler(function(err) self:reportError(err, "Background action") end)
    end,

    reportError = function(self, err, stage)
        self.diagnostics:show(err, stage)
    end,

    dispatch = function(self, request)
        if self.accountDeletionPending then request = "/delete-account" end
        PhotoViewer.close(self)
        if self.currentRoute == "/new" then Conversations.leave(self) end
        -- Every route change ends the open conversation's scope.
        self:closePages()
        self:installErrorHandler()
        self.currentRoute = type(request) == "string" and request
            or type(request) == "table" and request.path or "/"
        local ok, controller = xpcall(Application.dispatch, Diagnostics.traceback, self, request)
        if self.push then
            self.push:setActiveConversation(self.currentRoute == "/thread" and self.room and self.room.id or nil)
        end
        if ok then return controller end
        return self.diagnostics:controller(controller, "Opening screen")
    end,

    frame = function(self, content, tab)
        if tab then
            if not self.shell then
                self.shell = Shell.new(self:frame(), function(route) self:show(route) end, {
                    { "AppBarRefresh", t("refresh"), function()
                        if self.postsFeature and self.currentRoute:match("^/posts") then self.postsFeature:refresh()
                        else self:show(self.shell.routes[self.shell.active]) end
                    end },
                    { "AppBarSignOut", t("sign out"), function() self:signOut() end },
                })
            end
            if content then I18n:apply(content) end
            return self.shell:show(tab, content)
        end
        local screen = ui.Screen {
            Width = 390, Height = 844, ResizeMode = (PLATFORM == "ios" or PLATFORM == "android") and "CanResize" or "NoResize",
            -- The palette class is a StateClass so updateAppearance can replace it.
            ClearColor = colors.background,
            StyleSheet = "Chat/Styles/posts.css", StateClasses = "chat-" .. colors.appearance .. colors.lookClass,
        }
        if content then I18n:apply(content); screen:addChild(content) end
        return screen
    end,

    -- `direction` navigates as on Windows Phone: "Forward" going into a
    -- conversation or its info, "Backward" coming back out. The page in view goes out
    -- first and the next page comes in once it has gone.
    show = function(self, route, direction)
        ProfileAvatar.close(self)
        PhotoViewer.close(self)
        local request = {}
        self.pendingShow = request
        local leaving = PageTransition.leave(self.screen, direction, function()
            if self.pendingShow == request then self:navigate(route, direction) end
        end)
        if not leaving then return self:navigate(route, direction) end
    end,

    navigate = function(self, route, direction)
        if self.postsFeature then self.postsFeature:leave() end
        -- Polling follows the visible page: home() reactivates the inbox and
        -- each visit to a conversation starts its own scope.
        self:closePages()
        if self.scope then self.scope:deactivate() end
        self.navigationEpoch = (self.navigationEpoch or 0) + 1
        local epoch = self.navigationEpoch
        local controller = self:dispatch(route or "/")
        if self.navigationEpoch ~= epoch then return end
        local result = self:activate_controller(controller)
        if result then PageTransition.enter(self.screen, direction) end
        return result
    end,

    goBack = function(self, route) return self:show(route, "Backward") end,

    notice = function(self, text, error)
        if self.status then
            self.status:setTextContent(t(text or ""))
            self.status.StateClasses = error and "chat-error" or "chat-dim"
            self.status.Visible = text ~= nil and text ~= ""
        elseif error then
            self:reportError(text, "Request")
        end
    end,

    openRoom = function(self, room)
        -- Read up to this update: a newer message makes the room unread again.
        self.room, self.readRooms[room.id] = room, room.updated_at or room.created_at or true
        self:show("/thread", "Forward")
    end,

    unread = function(self, room)
        local seen = self.readRooms[room.id]
        local read = seen == true or type(seen) == "string" and (room.updated_at or room.created_at or "") <= seen
        return not read and (room.unread or 0) or 0
    end,

    roomTime = function(self, room)
        return C.time(room.updated_at or room.created_at)
    end,

    home = function(self)
        local navigation = self.navigationEpoch
        if not self.client then
            return self:frame(C.page(t("connect"), C.stack({ Spacing = 16 }, {
                C.text(t(self.configurationError.message), { WordWrap = true, class = "chat-error" }),
                C.text(t("Check your backend settings, then restart. Appwrite uses APPWRITE_ENDPOINT, APPWRITE_PROJECT_ID and APPWRITE_CHAT_FUNCTION_ID."), { WordWrap = true }),
            })))
        end
        if self.logoutPending then
            return self:frame(C.page(t("sign out"), C.stack({ Spacing = 16 }, {
                C.text(self.logoutError and t(self.logoutError) or t("Couldn't remove your saved login. Please retry signing out."), { WordWrap = true, class = "chat-muted" }),
                C.button(t("Retry sign out"), function() self:signOut() end, { Name = "RetrySignOut" }),
            })))
        end
        if self.restorePending then
            local loading = ui.Grid { Name = "SessionSplash", Background = C.brandBackground }
            loading:addChild(ui.ImageView { Name = "LoadingGradient", Src = "Chat/assets/splash-gradient.png",
                Stretch = "Fill", Foreground = "#ffffff", IgnoreHitTest = true })
            loading:addChild(ui.ImageView { Name = "LoadingLogo", Src = "Chat/assets/splash-mark.png",
                Width = 128, Height = 128, Stretch = "Uniform", Foreground = "#ffffff", IgnoreHitTest = true,
                MarginLeft = auto, MarginRight = auto, MarginTop = auto, MarginBottom = auto })
            loading:addChild(C.stack({ MarginLeft = auto, MarginRight = auto, MarginTop = auto,
                MarginBottom = auto, PaddingTop = 216, IgnoreHitTest = true }, {
                ui.ActivityIndicator { Name = "SessionLoading", Foreground = "#ffffff" },
            }))
            local screen = self:frame(loading)
            screen.RespectSafeArea, screen.ClearColor = false, C.brandBackground
            self.brandScreen = screen
            local epoch = self.sessionEpoch
            self:load(function()
                if self.navigationEpoch ~= navigation or self.sessionEpoch ~= epoch then return end
                local restored, err = self.client:restoreSession()
                if self.navigationEpoch ~= navigation or self.sessionEpoch ~= epoch then return end
                if restored or (err and (err.code == "unauthenticated" or err.status == 401 or err.status == 403)) then
                    self.restorePending = false
                    self:show("/")
                else
                    while screen:getFirstChild() do screen:getFirstChild():removeFromParent() end
                    screen.RespectSafeArea, screen.ClearColor = true, colors.background
                    self.brandScreen = nil
                    screen:addChild(C.page(t("reconnect"), C.stack({ Spacing = 16 }, {
                        C.text(t("Couldn't restore your session. Please try again."), { WordWrap = true, class = "chat-muted" }),
                        C.button(t("Retry"), function() self:show("/") end, { Name = "RetrySessionRestore" }),
                    })))
                end
            end)
            return screen
        end
        if not self.client:getSession() then self:resetSessionViews(); return self:auth() end
        local scope = self:dataScope()
        if self.shell and self.shell:has("Chats") then
            self.status = self.homeStatus
            -- Returning to the inbox refreshes it quietly; rows stay in place.
            scope:activate()
            scope:member("Rooms"):refresh { quiet = true }
            return self.shell:show("Chats")
        end
        local page = assert(filesystem.loadObject("Chat/Pages/Inbox"), "Missing Chat/Pages/Inbox")
        scope:attach(page)
        self.status = assert(page:findChild("InboxStatus"))
        self.homeStatus, self.pivot = self.status, page:findChild("Inbox")
        self.visibility:watch(page, scope)
        local screen = self:frame(page, "Chats")
        scope:activate()
        return screen
    end,

    signOut = function(self)
        self:closePages()
        if self.push then
            self.push:setBadge(0); self.push:setActiveConversation(nil)
            self.push:suspend()
        end
        self.sessionEpoch = (self.sessionEpoch or 0) + 1
        local ok, err = self.client:signOut()
        self.restorePending = false
        self.logoutPending = not ok and (err.code == "session_storage" or err.code == "push_cleanup")
        self.logoutError = self.logoutPending and err.message or nil
        self:resetSessionViews(); self:show()
        if not ok and not self.logoutPending then self:notice(err.message, true) end
    end,

    -- Reads the open conversation's newest page; a quiet refresh keeps the
    -- status line as it is.
    refreshMessages = function(self, options)
        local scope = self.threadScope
        if not scope or scope.disposed then return false end
        local messages = scope:member("Messages")
        if not messages.loaded then return messages:load() end
        return messages:refresh { quiet = options and options.quiet }
    end,

    -- Sends the composer, or saves the message being edited.
    sendMessage = function(self)
        local scope = self.threadScope
        if not scope or scope.disposed then return false end
        return scope:member("Composer"):submit()
    end,

    -- Message actions: tapping your own message (or any message, for group and
    -- channel staff) offers edit and delete; deletion asks once more.
    openMessageActions = function(self, message)
        local overlay, sheet, scope = self.messageActions, self.messageActionSheet, self.threadScope
        if not overlay or not scope or scope:member("Composer").submitting then return end
        local function show(items)
            while sheet:getFirstChild() do sheet:getFirstChild():removeFromParent() end
            for _, item in ipairs(items) do
                sheet:addChild(C.button(item[2], function() overlay.Visible = false; item[3]() end, { Name = item[1],
                    Height = 52, FontSize = 20, TextHorizontalAlignment = "Left", Padding = "16 0",
                    class = "chat-chrome " .. (item[4] or "chat-ink"), Background = colors.surface, BorderWidth = "0" }))
            end
            sheet.Height, overlay.Visible = #items * 52 + 16, #items > 0
        end
        local items = {}
        if message.values.CanEdit then items[#items + 1] = { "EditMessage", t("edit"), function() self:startEdit(message) end } end
        if message.values.CanDelete then
            -- Deleting removes the message for everyone, so confirm it first.
            items[#items + 1] = { "DeleteMessage", t("delete"), function()
                show {
                    { "ConfirmDeleteMessage", t("delete for everyone"), function() self:deleteMessage(message) end, "chat-error" },
                    { "CancelDeleteMessage", t("cancel"), function() end },
                }
            end, "chat-error" }
        end
        if message.values.CanReport then
            items[#items + 1] = { "ReportMessage", t("report or block"), function()
                self:openSafety(message.values.SenderId, message.key, message.values.Sender, "/thread")
            end }
        end
        show(items)
    end,

    openSafety = function(self, user, message, name, back)
        local session = self.client and self.client:getSession()
        if not session or not user or user == session.user.id then return end
        self.safetyTarget = { userId = user, messageId = message, name = name, back = back }
        self:show("/safety", "Forward")
    end,

    -- The composer edits a copy of the message; the unsent draft comes back
    -- once the edit is saved or cancelled.
    startEdit = function(self, message)
        local scope, room = self.threadScope, self.room
        if not scope or not room or message.values.RoomId and message.values.RoomId ~= room.id then return end
        if self.photoDrafts[room.id] then self:notice(t("Send or remove the photo before editing a message."), true); return end
        scope:member("Composer"):begin(message)
        self:notice("")
        if self.composer then self.composer:setFocus() end
    end,

    deleteMessage = function(self, message)
        local scope = self.threadScope
        if not scope then return end
        local composer = scope:member("Composer")
        if composer.submitting then return end
        scope:member("DeleteMessage"):execute({ item = message }, function(ok)
            if ok and composer.target == message then composer:cancel() end
        end)
    end,

    getMedia = function(self)
        return self.media
    end,

    openPhoto = function(self, attachment)
        return PhotoViewer.open(self, attachment)
    end,

    -- The click handler runs synchronously; the native picker suspends until
    -- the person chooses, so it needs an application coroutine.
    attachPhoto = function(self, scope)
        self:load(function() self:pickPhoto(scope) end)
    end,

    pickPhoto = function(self, scope)
        if scope.disposed or not self.room then return end
        local composer = scope:member("Composer")
        if composer.submitting then self:notice(t("Finish sending before adding another photo.")); return end
        if composer.target then self:notice(t("Finish editing before adding a photo.")); return end
        local room = self.room
        if #(self.photoDrafts[room.id] or {}) >= 9 then self:notice(t("Attach at most nine photos."), true); return end
        local media = self:getMedia()
        if not media then self:notice(t("Photo selection is unavailable on this platform."), true); return end
        self:notice(t("Preparing photo…"))
        local photo, err = media:pick()
        if self.room ~= room or scope.disposed then return end
        if not photo then
            self:notice(type(err) == "table" and err.message or err or t("Photo selection cancelled."),
                err ~= nil and not (type(err) == "table" and err.code == "cancelled"))
            return
        end
        local photos = self.photoDrafts[room.id] or {}
        if #photos >= 9 then self:notice(t("Attach at most nine photos."), true); return end
        if composer.submitting or composer.target then self:notice(t("Finish sending or editing before adding a photo.")); return end
        photos[#photos + 1] = photo
        self.photoDrafts[room.id] = photos
        updatePhotoDraft(composer, photos)
        self:notice(t("Photos ready. Add more, write a caption or send."))
    end,

    removePhoto = function(self, scope, position)
        local composer, room = scope:member("Composer"), self.room
        if composer.submitting then self:notice(t("The photos are being sent. Please wait.")); return end
        local photos = self.photoDrafts[room.id]
        if not photos then return end
        if #photos > 1 and not position then
            local overlay, sheet = self.messageActions, self.messageActionSheet
            while sheet:getFirstChild() do sheet:getFirstChild():removeFromParent() end
            local grid = ui.Grid { Columns = "1fr 1fr 1fr", Spacing = 4, Height = math.ceil(#photos / 3) * 88 }
            for index, photo in ipairs(photos) do
                local tile = ui.Grid { Height = 84 }
                local preview = photo.preview
                if not preview then preview = self.media:storePreview(photo.thumbnail, "draft-" .. tostring(photo)); photo.preview = preview end
                if preview then tile:addChild(ui.ImageView { Src = preview, Stretch = "UniformToFill", class = "avatar", IgnoreHitTest = true }) end
                tile:addChild(C.button(t("Remove photo %{index}", { index = index }), function()
                    overlay.Visible = false
                    if not scope.disposed and self.room == room then self:removePhoto(scope, index) end
                end, { Name = "RemoveDraftPhoto" .. index, Height = 44, MarginTop = auto,
                    class = "photo-time", BorderWidth = 0, FontSize = 14 }))
                grid:addChild(tile)
            end
            sheet:addChild(grid)
            sheet:addChild(C.button(t("cancel"), function() overlay.Visible = false end,
                { Name = "CancelRemovePhoto", Height = 44, BorderWidth = 0, class = "chat-link" }))
            sheet.Height, overlay.Visible = grid.Height + 60, true
            return
        end
        local photo = photos[position or 1]
        if not photo then return end
        if photo.attachment then
            local ok, err = self.client:discardPhoto(photo.attachment.id)
            if not ok then self:notice(err.message, true); return end
        end
        table.remove(photos, position or 1)
        self.photoDrafts[room.id] = #photos > 0 and photos or nil
        updatePhotoDraft(composer, photos)
        self:notice(t("Photo removed. Your message is still here."))
    end,

    -- Page scopes (the open conversation, a routed page) end with their page.
    closePages = function(self)
        local route = self.routeScope
        self.routeScope = nil
        if route then route:dispose() end
        local scope = self.threadScope
        if not scope then return end
        self.threadScope = nil
        if self.keepScroll then self.keepScroll(); self.keepScroll = nil end
        scope:dispose()
    end,

    -- A page from Data/Routes.xml: its scope shares the session's records;
    -- an ApplicationBar in the page docks to the bottom, as on every page.
    openRoute = function(self, path)
        if not self:dataScope() then return self:home() end
        local shared = self.sessionData
        local page, scope, route = self.routes:open(path, self, { provider = shared.provider, store = shared.store,
            host = shared.host, valid = shared.valid })
        I18n:apply(page)
        self.routeScope = scope
        self.status = page:findChild(route.status or "PageStatus", true)
        if self.status then self.status:setTextContent("") end
        self.visibility:watch(page, scope)
        local bar = page:findChild("AppBar")
        if bar then
            bar:removeFromParent()
            scope:attach(bar)
        end
        local back = route.back and function() self:goBack(route.back) end
        local pivot = C.page(t(route.header or ""), page, { Name = route.name, back = back,
            PreserveHeaderCase = route.headerFrom ~= nil })
        if route.headerFrom then
            local record, field = route.headerFrom:match("^(%w+)%.(%w+)$")
            local item = pivot:getFirstChild()
            scope:present(item, record)
            item:attachPropertyProgram("PivotItem.Header", "{DataContext/" .. field .. "}", "OneWay", true)
        end
        local screen = self:frame()
        if bar then Footer.layout(screen, pivot, bar, { class = "chat-background chat-ink" })
        else screen:addChild(pivot) end
        scope:activate()
        return screen
    end,

    thread = function(self)
        if not self.room then return self:home() end
        local room = self.room
        if not self:dataScope() then return self:home() end
        local shared = self.sessionData
        local scope = data.scope("Chat/Data/Conversation.xml", { provider = shared.provider, store = shared.store,
            host = shared.host, valid = shared.valid })
        self.threadScope = scope
        local store = scope.store
        scope:expose("Room", store:get("ChatRoom", room.id) or store:put("ChatRoom", room))
        local channel, readOnly = room.kind == "channel", room.can_post == false
        scope:expose("Thread", store:put("ChatThread", { id = "thread:" .. room.id, date = "", readOnly = readOnly,
            historyText = t("Earlier messages"),
            emptyTitle = channel and (readOnly and t("no posts yet") or t("your channel starts here")) or t("every good chat starts with a hello"),
            emptyHint = channel and (readOnly and t("New posts will appear here when the channel publishes.")
                or t("Publish your first update below.")) or t("Send the first message below.") }))
        local content = assert(filesystem.loadObject("Chat/Pages/Thread"), "Missing Chat/Pages/Thread")
        I18n:apply(content)
        local composerArea = assert(filesystem.loadObject("Chat/Pages/Composer"), "Missing Chat/Pages/Composer")
        I18n:apply(composerArea)
        self.messageList = content:findChild("Messages", true)
        local messages = scope:member("Messages")
        -- At the newest message the list follows new ones; otherwise the
        -- reader keeps their place, also when history loads above.
        self.keepScroll = Scroll.keep(self.messageList, content:findChild("MessageItems", true), messages.items)
        messages:listen(function(query)
            store:put("ChatThread", { id = "thread:" .. room.id, historyText = ChatProvider.historyText(query) },
                { partial = true })
        end)
        -- The first page is requested before the page binds, so it mounts loading.
        messages:set("RoomId", room.id)
        scope:attach(content)
        scope:attach(composerArea)
        self.composer = composerArea:findChild("Message", true)
        self.status = composerArea:findChild("ThreadStatus", true)
        self.status:setTextContent("")
        local composer = scope:member("Composer")
        composer.draft.Text = self.drafts[room.id] or ""
        if not readOnly then updatePhotoDraft(composer, self.photoDrafts[room.id]) end
        -- Leaving the conversation abandons an edit but keeps the unsent draft.
        local function keepDraft()
            if composer.target then composer:cancel() end
            self.drafts[room.id] = composer:values().Text
        end
        self.visibility:watch(content, scope)
        local footer = Footer { Name = "ThreadFooter", class = "frosted bar-top" }
        footer:addChild(composerArea)
        -- After Messenger: no command row. The title line goes back, as does a
        -- swipe in from the left edge, and the conversation's name opens its info.
        local screen = self:frame()
        local kind = room.kind == "group" and t("Messenger · group") or room.kind == "channel" and t("Messenger · channel") or nil
        Footer.layout(screen, C.page(room.name, content, { Name = "ThreadPage", Title = kind, ExtendBodyBehindHeader = true,
            PreserveHeaderCase = true,
            back = function() keepDraft(); self:goBack() end,
            details = function() keepDraft(); self:show("/details", "Forward") end }), footer,
            { class = "chat-background chat-ink" })
        -- A bottom sheet for one message's actions, dismissed by tapping outside.
        self.messageActions = ui.Node2D { Name = "MessageActionsMenu", Visible = false }
        self.messageActions:addChild(C.button("", function() self.messageActions.Visible = false end,
            { Name = "DismissMessageActions", Height = auto, BorderWidth = "0", Background = "#00000000" }))
        self.messageActionSheet = C.stack({ Name = "MessageActionSheet", Height = 120, MarginTop = auto,
            Padding = "0 8", class = "chat-chrome" })
        self.messageActions:addChild(self.messageActionSheet)
        screen:addChild(self.messageActions)
        scope:activate()
        return screen
    end,

    newRoom = Conversations.newRoom,
    posts = function(self)
        if not self.postsFeature then self.postsFeature = require("Chat/Scripts/posts").new(self, self.postsOptions) end
        return self.postsFeature
    end,
    openPerson = function(self, id, name) return self:posts():openProfile(id, name) end,
    messagePerson = Social.messagePerson,
    sharePost = Social.sharePost,
    -- Contacts (Pages/Contacts.xml) shares the session's Inbox scope; like the
    -- inbox, the page is retained while the shell lives.
    contactsView = function(self)
        if not self.client or not self.client:getSession() then return self:home() end
        local scope = self:dataScope()
        local function refresh()
            local contacts, recent = scope:member("Contacts"), scope:member("Recent")
            -- A failure from an earlier visit does not linger on a fresh one.
            scope:member("OpenContact"):clearError()
            scope:member("Rooms"):refresh { quiet = true }
            contacts:refresh { quiet = contacts.loaded }
            recent:refresh { quiet = recent.loaded }
        end
        if self.shell and self.shell:has("Contacts") then
            self.status = self.contactsStatus
            local screen = self.shell:show("Contacts")
            refresh()
            return screen
        end
        local page = assert(filesystem.loadObject("Chat/Pages/Contacts"), "Missing Chat/Pages/Contacts")
        scope:attach(page)
        self.contactsPanorama = page:findChild("ContactsPanorama", true)
        self.contactsStatus = page:findChild("ContactsStatus", true)
        self.status = self.contactsStatus
        self.visibility:watch(page, scope)
        local screen = self:frame(page, "Contacts")
        scope:activate()
        refresh()
        return screen
    end,
    profile = Identity.profile,
    auth = Identity.auth,

    -- An interactive sign-in finished. A new account (one without a picture)
    -- gets a random character and the picture step before carrying on.
    signedIn = function(self, resume)
        self:resetSessionViews()
        if ProfileAvatar.assignRandom(self) then
            self.pictureResume = resume
            return self:show("/welcome-picture")
        end
        if resume then resume(self) else self:show() end
    end,

    ["/"] = function(self) return self:home() end,
    ["/thread"] = function(self) return self:thread() end,
    ["/new"] = function(self) return self:newRoom() end,
    ["/contacts"] = function(self) return self:contactsView() end,
    ["/profile"] = function(self) return self:profile() end,
    ["/welcome-picture"] = function(self) return ProfileAvatar.welcome(self) end,
    ["/me"] = function(self) return Social.me(self) end,
    ["/share-post"] = function(self) return Social.sharePage(self) end,
    ["/posts"] = function(self) return self:posts():page("/posts") end,
    ["/posts/search"] = function(self) return self:posts():page("/posts/search") end,
    ["/posts/write"] = function(self) return self:posts():page("/posts/write") end,
    ["/posts/compose"] = function(self) return self:posts():page("/posts/compose") end,
    ["/posts/post"] = function(self) return self:posts():page("/posts/post") end,
    ["/posts/user"] = function(self) return self:posts():page("/posts/user") end,
    ["/posts/me"] = function(self) return self:posts():page("/posts/me") end,
    ["/posts/report"] = function(self) return self:posts():page("/posts/report") end,
    ["/posts/blocked"] = function(self) return self:posts():page("/posts/blocked") end,
    ["/delete-account"] = function(self) return require("Chat/views/account_deletion").open(self) end,
    ["/safety"] = function(self) return require("Chat/views/safety").open(self) end,
    ["/privacy"] = function(self)
        local page = assert(filesystem.loadObject("Chat/Pages/Privacy"), "Missing Chat/Pages/Privacy")
        local policy = assert(filesystem.readTextFile("Chat/assets/privacy.md"), "Missing bundled Chat privacy policy")
        local publicPosts = assert(filesystem.readTextFile("Chat/assets/public-posts-privacy.md"), "Missing public-post disclosure")
        page:findChild("PrivacyPolicyText", true).Source = policy .. "\n\n" .. publicPosts
        return self:frame(C.page(t("Privacy policy"), page, {
            back = function() self:goBack(self.client and self.client:getSession() and "/profile" or "/auth") end,
        }))
    end,
    ["/rules"] = function(self)
        local page = assert(filesystem.loadObject("Chat/Pages/CommunityRules"), "Missing Chat/Pages/CommunityRules")
        page:findChild("CommunityRulesText", true).Source = assert(filesystem.readTextFile("Chat/assets/community-rules.md"))
        local button, status = page:findChild("AcceptCommunityRules", true), page:findChild("CommunityRulesStatus", true)
        local session, busy = self.client and self.client:getSession(), false
        button.Visible = session ~= nil
        button.Click = function()
            if busy then return end
            busy = true
            local result, err = self.client:acceptRules()
            busy = false
            if not self.client:getSession() or self.client:getSession().user.id ~= session.user.id then return end
            status:setTextContent(result and t("Community rules accepted.") or t(err.message))
            status.Visible, status.StateClasses = true, result and "chat-muted" or "chat-error"
            if result then button.Visible = false end
        end
        return self:frame(C.page(t("Community rules"), page, {
            back = function() self:goBack(session and "/profile" or "/auth") end,
        }))
    end,
    ["/auth"] = function(self) return self:auth() end,
    ["/auth/email"] = function(self) return Identity.auth(self, "email") end,
    ["/auth/signup"] = function(self) return Identity.auth(self, "signup") end,
    ["/auth/code"] = function(self) return Identity.auth(self, "code") end,
    ["/auth/options"] = function(self) return Identity.auth(self, "options") end,
    ["/auth/magic"] = function(self) return Identity.auth(self, "magic") end,
    ["/auth/magic-sent"] = function(self) return Identity.auth(self, "magic-sent") end,

    -- Follow an OS appearance change. Views take palette colours from CSS roles
    -- under the Screen's StateClasses, so replacing them restyles every built
    -- view, retained tabs included, without rebuilding pages or losing drafts.
    updateAppearance = function(self)
        if not colors.refresh() then return false end
        for _, screen in pairs { self.screen, self.shell and self.shell.screen, self.newScreen, self.settingsScreen } do
            screen.StateClasses = "chat-" .. colors.appearance .. colors.lookClass
            if screen ~= self.brandScreen then screen.ClearColor = colors.background end
        end
        if self.postsFeature then self.postsFeature:updateAppearance() end
        return true
    end,

    run = function(self)
        self:installErrorHandler()
        self.screen:post("Window.Paint", renderer.getSize())
        for message in system.getMessage do
            if self:updateAppearance() then self.screen:post("Window.Paint", renderer.getSize()) end
            if message:is("Window.Closed") then
                self:closePages()
                Conversations.dispose(self)
                if self.push then self.push:suspend() end
                if self.signin then self.signin:suspend() end
                async.set_error_handler(nil)
                return
            end
            for _, scope in ipairs { self.scope, self.threadScope } do
                if message:is("Window.Deactivated") then scope:setForeground(false)
                elseif message:is("Window.Activated") then scope:setForeground(true) end
            end
            if self.signin and message:is("Window.Activated") then async.run(function() self.signin:poll() end) end
            if self.push then
                if message:is("Window.Deactivated") then self.push:setForeground(false)
                elseif message:is("Window.Activated") then self.push:setForeground(true) end
            end
            local ok, failure = xpcall(function()
                local result = system.dispatchMessage(self.screen, message)
                if message:is("Window.Paint") then self.diagnostics:checkLayout(); self:afterPaint()
                elseif result then self.screen:post("Window.Paint", renderer.getSize()) end
                system.translateMessage(message)
            end, Diagnostics.traceback)
            if not ok then self:reportError(failure, "Event dispatch") end
        end
    end,
}

return App
