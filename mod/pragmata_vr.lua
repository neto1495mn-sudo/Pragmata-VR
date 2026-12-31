-- Pragmata VR: first person camera, HUD, Quest controllers, both hands and weapon (v0.4)
-- Reloadable: callbacks are registered once and call the functions stored in PVR.
PVR = PVR or {}
local M = PVR
local CFG_FILE = "pragmata_vr.json"
local defaults = { enabled = true, up = 0.08, forward = 0.10, smooth = 0.15, level = true, no_recoil = true, hide_head = true,
    hack = true, hack_size = 0.30, hack_right = -0.10, hack_up = 0.14, hack_fwd = 0.30, hud = true, hud_dist = 2.0, hud_size = 0.8,
    reticle = true, beam_panel = true, stand = true, hud_curve = true, flat_cam = true, menu_side = true, title_room = true, black_load = true, hide_ui2120 = true, hide_idle_fades = true, opt_far_shadows = true, opt_dead_fx = true, opt_vol_occl = true, opt_cpu_affinity = true, native = false, native_hands = false, native_body = false, native_pad = false, native_extra = false, native_hack = false, reticle_size = 0.6, god = false, depth3d = 1.0, world_scale = 1.0, char_scale = 1.0, quest = true, gun_hand = true, left_hand = true, only_hands = true, face_view = true, hide_partner = true, hack_aim = true, gun_pitch = 60, gun_kick = 1.0, gun_weight = 1.2, drones_fwd = 1.7, hold_weapon = true, gun_x = 0, gun_y = 0, gun_z = 0, res_scale = 100, hack_fixed = true, hack_touch = true, hack_mark = true, tip = 1.0, fix_black = false, enemy_ai = false, pick_weapon = true, pick_size = 1.0, hud_lock = false, hud_walk = true, text_lock = true, text_size = 0.85, text_dist = 1.4, prompt_size = 1.5, walk_look = true, body_axis = true, linear_move = true, wrist_close = 0.02, wrist_back = 0.02, hand_over = true, hand_fade = true, hud_no_blur = true, hand_front = false, covered = 0.08 }
local was = M.cfg                                        -- this session's, when the mod is loaded again
M.cfg = json.load_file(CFG_FILE) or {}
for k, v in pairs(defaults) do if M.cfg[k] == nil then M.cfg[k] = v end end
-- Cheats for tests: off when the game opens; once switched on they stay until switched off or the game is closed.
M.cfg.god, M.cfg.ammo = was and was.god or false, was and was.ammo or false
M.active, M.reason, M.rel, M.err = false, "starting", nil, nil
M.last_time = os.clock()

local HEAD_MATS = { ch0000_00_HeadGimic = true, ch0000_00_Head = true }

local function player_transform()
    local cm = sdk.get_managed_singleton("app.CharacterManager")
    local h = cm and cm:call("getPlayerHandle()")
    local go = h and h:call("get_GameObject")
    return go and go:call("get_Transform")
end

local function child_named(tr, name)
    local c = tr:call("get_Child")
    while c do
        local go = c:call("get_GameObject")
        if go and go:call("get_Name") == name then return c end
        c = c:call("get_Next")
    end
end

local function mesh_of(t)
    return t and t:call("get_GameObject"):call("getComponent(System.Type)", sdk.typeof("via.render.Mesh"))
end

-- What to hide: "none", "head", or "body" (everything but the hands and the weapon in the hand).
local function hide_mode()
    return M.cfg.only_hands and "body" or M.cfg.hide_head and "head" or "none"
end

local function extra(name, ...)                               -- plugin/pv_extra.inl: true when C++ did it
    local f = M.cfg.native_extra and _G.pvn and pvn[name]
    if not f then return false end
    local ok, a = pcall(f, ...)
    if not ok then M.native_err = tostring(a); return false end
    return true, a
end

-- In the hack the finger hand (left) turns see-through to show the grid behind it: solid at the finger tips, fading up
-- the finger. The hand material takes a solidity map (red) in its ATOC slot, cut by the alpha test; ours is made of dots
-- (tools/hand_fade.py, in natives/STM/PragmataVR, read by the loose texture loader). The game has it white, the test
-- off and AlphaTestRef 0.5; at 0.5 the dots of the palm are all cut away.
-- Both gloves share one material and one mapping (mirrored), so the gun hand gets a solid copy drawn over it: a second
-- mesh with only the gloves, its left arm sent away and its right arm posed like the character's every frame.
local ATOC, ALPHA_REF = 2, 39          -- place of the texture and of the variable in ch0000_00_Hand (the game has no lookup)
local GLOVE = { "Forearm", "Forearm_Twist_0", "Forearm_Twist_1", "Forearm_Twist_2", "Forearm_Twist_3", "Hand", "Palm",
    "Thumb1", "Thumb2", "Thumb3", "IndexF1", "IndexF2", "IndexF3", "MiddleF1", "MiddleF2", "MiddleF3",
    "RingF1", "RingF2", "RingF3", "PinkyF1", "PinkyF2", "PinkyF3" }

local function gun_glove(tr, mesh, want)
    local g = M.glove
    if g and (not want or g.body ~= mesh:get_address()) then
        pcall(function() g.go:call("destroy", g.go) end)
        M.glove, g = nil, nil
    end
    if not want or g then return end
    local body = child_named(tr, "Body")
    local go = sdk.find_type_definition("via.GameObject"):get_method("create(System.String)"):call(nil, "PragmataVR_GunHand"):add_ref()
    M.glove = { go = go, body = mesh:get_address(), joints = {} }
    local copy = go:call("createComponent(System.Type)", sdk.typeof("via.render.Mesh")):add_ref()
    copy:call("setMesh", mesh:call("getMesh"))
    copy:call("set_Material", mesh:call("get_Material"))
    copy:call("set_DrawShadowCast", false)
    for i = 0, copy:call("get_MaterialNum") - 1 do
        copy:call("setMaterialsEnable", i, copy:call("getMaterialName", i):match("_Hand$") ~= nil)
    end
    local t = go:call("get_Transform")
    t:call("set_Parent", body)
    t:call("set_LocalPosition", Vector3f.new(0, 0, 0))
    t:call("set_LocalRotation", Quaternion.new(1, 0, 0, 0))
    local left = t:call("getJointByName", "L_Shoulder")
    if left then left:call("set_LocalPosition", Vector3f.new(0, -1000, 0)) end
    for _, n in ipairs(GLOVE) do
        local j, from = t:call("getJointByName", "R_" .. n), tr:call("getJointByName", "R_" .. n)
        if j and from then table.insert(M.glove.joints, { j:add_ref(), from:add_ref(), n == "Forearm" or n == "Hand" }) end
    end
end

-- Right after the arm is posed, before the scene is locked for drawing: posed any later, the copy is drawn one
-- frame behind the arm and shows as a second, trembling hand.
function M.pose_glove()
    for _, q in ipairs(M.glove and M.glove.joints or {}) do
        if q[3] then q[1]:call("set_LocalScale", q[2]:call("get_LocalScale")) end   -- the wrist is closed by these
        q[1]:call("set_Position", q[2]:call("get_Position"))
        q[1]:call("set_Rotation", q[2]:call("get_Rotation"))
    end
end

local function hand_fade(tr)
    local mesh = tr and mesh_of(child_named(tr, "Body"))
    if not mesh then return end
    local want = M.cfg.hand_fade and M.hack_at ~= nil and os.clock() - M.hack_at < 0.3 or false
    for i = 0, mesh:call("get_MaterialNum") - 1 do
        if mesh:call("getMaterialName", i):match("_Hand$") then
            if mesh:call("get_ForceAlphaTest") ~= want then            -- only this turns the test on
                local path = want and "PragmataVR/hand_fade_finger.tex" or "systems/rendering/NullWhite.tex"
                M.fade_res = M.fade_res or {}
                if not M.fade_res[path] then
                    local r = sdk.create_resource("via.render.TextureResource", path)
                    if not r then return end
                    M.fade_res[path] = r:add_ref():create_holder("via.render.TextureResourceHolder"):add_ref()
                end
                -- A texture just asked for is refused until it has loaded: tried again next frame.
                if not pcall(mesh.call, mesh, "setMaterialTexture", i, ATOC, M.fade_res[path]) then return end
                mesh:call("setMaterialFloat", i, ALPHA_REF, want and 0.2 or 0.5)
                mesh:call("set_ForceAlphaTest", want)
            end
            gun_glove(tr, mesh, want)
            return
        end
    end
end

local function set_hidden(tr, mode)
    if extra("hidden", tr:get_address(), mode, M) then return end
    local mesh = mesh_of(child_named(tr, "Body"))
    if mesh then
        local n, has_hand = mesh:call("get_MaterialNum") - 1, false
        for i = 0, n do if mesh:call("getMaterialName", i):match("_Hand$") then has_hand = true end end
        M.mat_was = M.mat_was or {}                     -- as the game had it, to give back later
        for i = 0, n do
            local name = mesh:call("getMaterialName", i)
            local hide = mode ~= "none" and HEAD_MATS[name] or mode == "body" and has_hand and not name:match("_Hand$")
            if hide then
                if M.mat_was[name] == nil then M.mat_was[name] = HEAD_MATS[name] or mesh:call("getMaterialsEnable", i) end
                mesh:call("setMaterialsEnable", i, false)
            elseif M.mat_was[name] ~= nil then
                mesh:call("setMaterialsEnable", i, M.mat_was[name])
                M.mat_was[name] = nil
            end
        end
    end
    for _, n in ipairs({ "Head", "ch01000_face" }) do
        local m = mesh_of(child_named(tr, n))
        if m then m:call("set_DrawDefault", mode == "none") end
    end
    -- Waist pack and the weapons carried on the body.
    local body = child_named(tr, "Body")
    for _, t in pairs({ body and child_named(body, "Hip_Carry") or false, child_named(tr, "Hip_CarryDummy") or false }) do
        if t then
            local m = mesh_of(t)
            if m then m:call("set_DrawDefault", mode ~= "body") end
            local c = t:call("get_Child")
            while c do
                m = mesh_of(c)
                if m then m:call("set_DrawDefault", mode ~= "body") end
                c = c:call("get_Next")
            end
        end
    end
    -- Weapons stowed on the back arms (seen behind the shoulders when running): everything "wp" not in the hand.
    M.stowed = M.stowed or {}                               -- the ones we switched off, to give back
    local c = tr:call("get_Child")
    while c do
        local name = c:call("get_GameObject"):call("get_Name")
        if name:match("^wp%d") then
            local off = mode == "body" and c:call("get_ParentJoint") ~= "R_Wep"
            local part = c
            while part do
                local m = mesh_of(part)
                local key = part:call("get_GameObject"):call("get_Name")
                if m and off and m:call("get_DrawDefault") then
                    m:call("set_DrawDefault", false); M.stowed[key] = true
                elseif m and not off and M.stowed[key] then
                    m:call("set_DrawDefault", true); M.stowed[key] = nil
                end
                if part == c then part = c:call("get_Child") else part = part:call("get_Next") end
            end
        end
        c = c:call("get_Next")
    end
    M.hidden = mode
end

-- Diana rides on the character's back (child "ch05000"). Hide her ONLY while attached to Hugh's back in active
-- first-person gameplay; keep direct refs to every hidden part so she always reappears in cutscenes or when she
-- detaches from Hugh's back to walk on her own.
local function partner_restore_lua()
    for _, item in ipairs(M.partner_objs or {}) do
        pcall(function()
            if item.who:call("get_Valid") then item.who:call(item.set, item.was) end
        end)
    end
    M.partner_objs, M.partner_root, M.partner_was = nil, nil, nil
end

function M.partner(tr, hide)
    if M.cfg.native_hands and _G.pvn and pvn.partner then
        if not hide and M.partner_objs then partner_restore_lua() end
        local ok, e = pcall(pvn.partner, tr and tr:get_address() or nil, hide and true or false, M)
        if ok then return end
        M.native_err = tostring(e)
    end
    local root = tr and child_named(tr, "ch05000")
    if not hide or not root then
        if M.partner_objs or M.partner_was then partner_restore_lua() end
        return
    end
    if M.partner_root and M.partner_root:get_address() ~= root:get_address() then
        partner_restore_lua()
    end
    M.partner_root = M.partner_root or root:add_ref()
    M.partner_objs = M.partner_objs or {}
    M.partner_was = M.partner_was or {}
    local c = root:call("get_Child")
    while c do
        local go = c:call("get_GameObject")
        local name, m = go:call("get_Name"), mesh_of(c)
        local get, set, who = "get_DrawDefault", "set_DrawDefault", m
        if name == "Hair_Strand" then get, set, who = "get_DrawSelf", "set_DrawSelf", go end
        if who then
            if M.partner_was[name] == nil then
                local orig = who:call(get)
                M.partner_was[name] = orig
                M.partner_objs[#M.partner_objs + 1] = { who = who:add_ref(), set = set, was = orig }
            end
            if who:call(get) then who:call(set, false) end
        end
        c = c:call("get_Next")
    end
end

-- Gives the forearm and hand bones their size back (they are shrunk to close the floating hand).
function M.open_wrist(tr, s)
    if not (M.closed and M.closed[s]) then return end
    M.closed[s] = nil
    for _, n in ipairs({ "_Forearm", "_Hand" }) do
        local j = tr:call("getJointByName", s .. n)
        if j then j:call("set_LocalScale", Vector3f.new(1, 1, 1)) end
    end
end

-- Size of the characters, the player included (hands, weapon and eye height follow): each root object is scaled.
-- `own` is the player's transform; k = 1 gives everyone back the size they had.
function M.scale_chars(own, k)
    if extra("scale", own:get_address(), k, M) then return end
    M.scaled = M.scaled or {}
    if math.abs(k - 1) < 0.001 then
        for _, c in pairs(M.scaled) do pcall(function() c.tr:call("set_LocalScale", c.was) end) end
        M.scaled = {}
        return
    end
    local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
    local all, seen = scene:call("findComponents(System.Type)", sdk.typeof("app.CharacterCore")):get_elements(), {}
    for _, core in pairs(all) do
        local tr = core:call("get_GameObject"):call("get_Transform")
        local at = tr:get_address()
        local parent = tr:call("get_Parent")
        if parent and parent:get_address() == own:get_address() then    -- Diana on the back: grows with the player
            if M.scaled[at] then tr:call("set_LocalScale", M.scaled[at].was) end
        else
            local c = M.scaled[at]
            if not c then
                local w = tr:call("get_LocalScale")
                c = { tr = tr:add_ref(), was = Vector3f.new(w.x, w.y, w.z) }
            end
            seen[at] = c
            tr:call("set_LocalScale", Vector3f.new(c.was.x * k, c.was.y * k, c.was.z * k))
        end
    end
    M.scaled = seen
end

-- The drones of the Colmeia (wp7600) hover over the head, out of sight in first person. While idle (no enemy) they are
-- drawn exactly as the game flies them, only pushed forward, towards where the player looks. The game gets its own
-- position back before it moves them again, so their behaviour does not change.
function M.cpp(name)                                        -- this part in C++ (plugin/pv_view.inl), if switched on
    return M.cfg.native_body and _G.pvn and pvn[name] or nil
end
local function cpp_call(name, ...)                           -- true when C++ did it
    local f = M.cpp(name)
    if not f then return false end
    local ok, a = pcall(f, ...)
    if not ok then M.native_err = tostring(a) end
    return ok and a ~= false
end
M.cpp_call = cpp_call

local function drone_tr(ch)
    local tr = ch:call("get_GameObject"):call("get_Transform")
    local q = tr:call("get_Position")
    local rec = M.drone_pos and M.drone_pos[tr:get_address()]
    local ours = rec and math.abs(q.x - rec.set[1]) + math.abs(q.y - rec.set[2]) + math.abs(q.z - rec.set[3]) < 0.002
    return tr, q, rec, ours
end

function M.drone_back(ch)                                   -- app.weapon.Wp7600Child, before its update
    if M.cpp_call("drone_back", ch:get_address()) then return end
    local tr, _, rec, ours = drone_tr(ch)
    if ours then tr:call("set_Position", Vector3f.new(rec.was[1], rec.was[2], rec.was[3])) end
end

function M.drone_front(ch)                                  -- after its late update
    if M.cpp_call("drone_front", ch:get_address(), M) then return end
    local d = M.cfg.drones_fwd
    if not (d > 0 and M.cfg.enabled and M.active and M.pose) then return end
    if not ch:call("get_Flied") or ch:call("get_Stored") or not ch:call("get_IsIdle") or ch:call("getCurrentTarget") then return end
    local P, q, m = M.pose, vrmod:get_rotation_offset(), vrmod:get_rotation(0)
    local b = q * Vector3f.new(m[2].x, m[2].y, m[2].z)      -- headset "backwards", tracking space
    local x, z = -(P.rx * b.x - P.fx * b.z), -(P.rz * b.x - P.fz * b.z)
    local now = os.clock()
    if x * x + z * z > 0.04 then                            -- not looking straight up or down
        local want = math.atan(x, z)
        if not M.drone_yaw or now - M.drone_t > 0.5 then M.drone_yaw, M.drone_t = want, now end
        local turn = (want - M.drone_yaw + math.pi) % (2 * math.pi) - math.pi
        M.drone_yaw, M.drone_t = M.drone_yaw + turn * (1 - math.exp(-(now - M.drone_t) / 0.35)), now
    end
    if not M.drone_yaw then return end
    local tr, at, rec, ours = drone_tr(ch)
    local was = ours and rec.was or { at.x, at.y, at.z }
    local set = { was[1] + d * math.sin(M.drone_yaw), was[2], was[3] + d * math.cos(M.drone_yaw) }
    tr:call("set_Position", Vector3f.new(set[1], set[2], set[3]))
    M.drone_pos = M.drone_pos or {}
    M.drone_pos[tr:get_address()] = { was = was, set = set }
    M.drone_n = (M.drone_n or 0) + 1
end

-- The game only has the weapon in the hand while aiming. It has its own "force hold" request (used by animations):
-- asked every frame, the chosen weapon stays in the hand. Not in menus or cutscenes.
function M.hold_weapon(driver)                              -- app.PlayerItemControlDriver, before its weapon update
    if M.cpp_call("hold", driver:get_address(), M) then return end
    if not (M.cfg.hold_weapon and M.cfg.enabled and M.active and M.playing()) then return end
    local unit = driver:get_field("_ForceHoldWeaponSequence")
    if unit then unit:call("request", true); M.hold_n = (M.hold_n or 0) + 1 end
end

local function deactivate(why)
    M.reason = why
    M.gun = nil
    M.hack_at = nil
    pcall(hand_fade, player_transform())
    if M.unface then pcall(M.unface) end
    if M.active or (M.hidden and M.hidden ~= "none") or M.partner_was or M.partner_objs then
        M.active, M.rel = false, nil
        local tr = player_transform()
        if tr then set_hidden(tr, "none"); M.open_wrist(tr, "R"); M.open_wrist(tr, "L"); pcall(M.scale_chars, tr, 1) end
        pcall(M.partner, tr, false)
    end
end

-- Position AND direction: without the direction the HUD can end up behind the player.
-- Height of the head joint for the view. The game walks and fights hunched (0.97 to 1.57 m, 1.65 m upright), which in the
-- headset feels like being short and bobbing. So the upright height of the skeleton is used, except when the body is really
-- down (below 0.95 m it fades to the animated height, reached at 0.65 m) or when the ceiling is lower than that.
function M.stand_height(tr, head, root, h, now)
    local S, size = M.stand, M.char_factor()
    local at = tr:get_address()
    if not S or S.at ~= at then
        local chain, j = {}, head
        while j do table.insert(chain, 1, j); j = j:call("get_Parent") end
        local pos, rot = Vector3f.new(0, 0, 0), Quaternion.new(1, 0, 0, 0)
        for _, k in ipairs(chain) do
            pos, rot = pos + rot * k:call("get_BaseLocalPosition"), rot * k:call("get_BaseLocalRotation")
        end
        S = { at = at, up = pos.y, room = 9, t = 0 }
        M.stand = S
    end
    if S.up < 1.2 or S.up > 2.2 then return h end           -- not a skeleton we know
    if now - S.t > 0.1 then
        S.t = now
        S.room = 0.8 + M.trace(Vector3f.new(root.x, root.y + 0.8, root.z), Vector3f.new(root.x, root.y + 2.8, root.z), 2)
    end
    local w = math.max(0, math.min(1, (h / size - 0.65) / 0.3))
    local y = h + (S.up * size - h) * w
    return math.max(h, math.min(y, S.room - 0.15 - math.max(0, M.cfg.up)))
end
function M.recenter()
    vrmod:set_standing_origin(vrmod:get_position(0))
    vrmod:recenter_view()
end

-- F9 recentres. Also recentre by itself a few seconds after the headset is picked up from rest.
function M.watch_headset(now)
    if M.cfg.native_extra and _G.pvn and pvn.watch then
        local key = reframework:is_key_down(0x78)           -- F9 recentres
        if key and not M.key then M.recenter() end
        M.key = key
        if extra("watch", now, M) then return end
    end
    local key = reframework:is_key_down(0x78)
    if key and not M.key then M.recenter() end
    M.key = key
    local p = vrmod:get_position(0)
    local o = M.rest
    if not o or math.abs(p.x - o.x) + math.abs(p.y - o.y) + math.abs(p.z - o.z) > 0.01 then
        if o and now - o.t > 15 then M.recenter_at = now + 5 end
        M.rest = { x = p.x, y = p.y, z = p.z, t = now }
    end
    if M.recenter_at and now > M.recenter_at then M.recenter_at = nil; M.recenter() end
end

-- World scale: a world that looks `world_scale` times bigger is one where the eyes are closer together and the head
-- and hands move less, all by the same factor. The hand models shrink by it too, so they keep their real size.
function M.char_factor()
    return math.max(0.5, math.min(2, M.cfg.char_scale or 1))
end

function M.world_factor()
    return 1 / math.max(0.5, math.min(2, M.cfg.world_scale or 1))
end

-- 3D strength: REFramework moves the view sideways to each eye. Right before each eye is drawn, move the
-- camera back by the part not wanted (0 = both eyes at the same point, no depth), and undo it afterwards.
-- LockScene is too early for this: it runs once per pair of eyes.
function M.eye_begin()
    if M.load_box then pcall(M.load_box_move) end
    M.eye_undo = nil
    if M.cpp_call("eye_begin", M) then return end
    M.eye_undo = nil
    local k = M.cfg.depth3d * M.world_factor()
    if not M.active or math.abs(k - 1) < 0.001 then return end
    local cam = sdk.get_primary_camera()
    if not cam then return end
    local joint = cam:call("get_GameObject"):call("get_Transform"):call("get_Joints"):get_element(0)
    local e = vrmod:get_current_eye_transform(false)[3].x * (1 - k)
    local p, r = joint:call("get_Position"), joint:call("get_AxisX")
    joint:call("set_Position", Vector3f.new(p.x - r.x * e, p.y - r.y * e, p.z - r.z * e))
    M.eye_undo = { j = joint, x = r.x * e, y = r.y * e, z = r.z * e }
end

function M.eye_end()
    if _G.pvn and pvn.eye_end then pvn.eye_end() end          -- nothing to undo when C++ did not move it
    local u = M.eye_undo
    if not u then return end
    M.eye_undo = nil
    local p = u.j:call("get_Position")
    u.j:call("set_Position", Vector3f.new(p.x + u.x, p.y + u.y, p.z + u.z))
end

-- Quest controllers as a gamepad, laid out for motion controls:
--   right grip = LT (aim)            right trigger = RT (shoot)
--   left trigger = RB (dodge, hold = Lim Eraser)     left grip = LB (interact), held while squeezed
--   A jump/hover, B repair (hold), X scan, Y interact, stick clicks = L3 run / R3 reset camera, both = Overdrive
--   left menu button = Start (pause); with the left grip held = Select (reset hacking)
--   left grip held: Y = Start and X = Select also work; in menus the right stick = D-pad.
--   Weapons are chosen with R3 held (the left grip no longer changes them while playing).
-- Added on top of whatever a real gamepad is doing. Runs right after the game reads its devices (UpdateHID).
local PAD = { up = 1, down = 2, left = 4, right = 8, Y = 16, A = 32 + 131072, X = 64, B = 128 + 262144,
    LB = 256, LT = 512, RB = 1024, RT = 2048, L3 = 4096, R3 = 8192, select = 16384, start = 32768 }
function M.read_quest()
    if M.sim then return M.sim end                      -- simulated input, for tests
    local ls, rs = vrmod:get_left_joystick(), vrmod:get_right_joystick()
    local c = vrmod:get_controllers()
    if #c < 2 then return end
    local a, b = vrmod:get_position(c[1]), vrmod:get_position(c[2])
    if a.x == 0 and a.y == 0 and a.z == 0 and b.x == 0 and b.y == 0 and b.z == 0 then return end   -- asleep
    local function on(act, src) return vrmod:is_action_active(act, src) end
    local trig, grip, jc = vrmod:get_action_trigger(), vrmod:get_action_grip(), vrmod:get_action_joystick_click()
    local ab, bb = vrmod:get_action_a_button(), vrmod:get_action_b_button()
    local l, r = vrmod:get_left_stick_axis(), vrmod:get_right_stick_axis()
    -- The left menu button arrives from REFramework as a one shot "pause" flag.
    local menu = M.cfg.quest and vrmod:should_handle_pause()
    if menu then vrmod:set_handle_pause(false) end
    return { menu = menu, LT = on(grip, rs), RT = on(trig, rs), RB = on(trig, ls), mod = on(grip, ls), L3 = on(jc, ls), R3 = on(jc, rs),
        X = on(ab, ls), Y = on(bb, ls), A = on(ab, rs), B = on(bb, rs), lx = l.x, ly = l.y, rx = r.x, ry = r.y }
end

-- With no real pad on the PC the game stays in mouse and keyboard mode and the camera ignores the stick.
-- While the Quest controllers are awake the game is kept in game pad mode; otherwise the game decides.
local MODE_PAD = 2674530006                                     -- app.hid.DeviceDefinition.InputMode_GamePad_Hash
function M.force_pad_mode()
    local ds = sdk.get_managed_singleton("app.hid.DeviceSystem")
    if ds and ds:get_field("HIDInputModeHash") ~= MODE_PAD then
        ds:set_field("HIDInputModeHash", MODE_PAD)
        M.mode_n = (M.mode_n or 0) + 1
    end
end

-- The game waits 0.2 s between two hacking steps, too slow for a finger. Shortened only while the finger hacks.
function M.hack_pace(fast)
    if M.cfg.native_pad and _G.pvn and pvn.pace then pvn.pace(fast and true or false, M); return end
    if not fast and not M.pace_old then return end
    local hm = sdk.get_managed_singleton("app.HackingManager")
    local data = hm and hm:get_field("_SnakePuzzleCommonUserData")
    if not data then return end
    if fast then
        local v = data:get_field("_MoveCoolTime")
        if v > 0.05 then M.pace_old = v; data:set_field("_MoveCoolTime", 0.03) end
    else
        data:set_field("_MoveCoolTime", M.pace_old); M.pace_old = nil
    end
end

-- The loose HUD stays where it is while the head turns, and swings to the front of the look while walking forward.
-- M.hud_turn: its angle from the game camera's front, positive to the right.
function M.turn_hud(dt)
    if M.cfg.native_pad and _G.pvn and pvn.turn_hud then pvn.turn_hud(dt, M); return end
    if not M.cfg.hud_walk then M.hud_turn = 0; return end
    M.hud_turn = M.hud_turn or 0
    if not M.fwd_at or os.clock() - M.fwd_at > 0.1 or not vrmod:is_hmd_active() then return end
    local q, m = vrmod:get_rotation_offset(), vrmod:get_rotation(0)
    local v = q * Vector3f.new(m[2].x, m[2].y, m[2].z)      -- headset "backwards", tracking space
    if v.x * v.x + v.z * v.z < 0.04 then return end
    local d = (math.atan(-v.x, v.z) - M.hud_turn + math.pi) % (2 * math.pi) - math.pi
    M.hud_turn = M.hud_turn + d * (1 - math.exp(-dt / 0.2))
end

-- Weapon picker, as in Half-Life: Alyx. Hold R3: the game's own weapon cross opens at the right hand and stays there.
-- Move the hand (or push the stick) towards a weapon and let go: the arrow of that weapon is pressed. Back in the
-- middle, nothing is chosen. The camera stays still meanwhile. A short R3 is still R3 (centre the camera), and with L3
-- held R3 goes straight to the game (Overdrive). Returns rx, ry, the R3 state for the game and the arrow, if any.
local function four_way(x, y, was, on, off)
    local l = math.sqrt(x * x + y * y)
    if l < (was and off or on) then return end
    local ax, ay = math.abs(x), math.abs(y)
    local upright = ay >= ax
    if was == "up" or was == "down" then upright = ay * 1.3 >= ax elseif was then upright = ay >= ax * 1.3 end
    return upright and (y > 0 and "up" or "down") or not upright and (x > 0 and "right" or "left") or nil
end
function M.pick_weapon(q, rx, ry, now)
    if not M.cfg.pick_weapon then M.pick = nil; return rx, ry, q.R3 end
    local arrow = M.pick_until and now < M.pick_until and M.pick_arrow or nil
    local k = M.pick
    if q.R3 and q.L3 then M.pick = { off = true }; return rx, ry, true end
    if q.R3 and not k and M.playing() then k = { at = now }; M.pick = k end
    if not k then return rx, ry, q.R3 and not M.active or M.r3_until ~= nil and now < M.r3_until, arrow end
    if k.off then
        if not q.R3 then M.pick = nil end
        return rx, ry, false
    end
    if not q.R3 then
        if not k.done then
            k.done = true
            if k.dir then M.pick_arrow, M.pick_until = k.dir, now + 0.1; arrow = k.dir; M.pick_n = (M.pick_n or 0) + 1
            elseif now - k.at < 0.3 then M.r3_until = now + 0.1 end
        end
        if rx * rx + ry * ry < 0.09 then M.pick = nil end       -- the camera waits for the stick to be let go
        return 0, 0, M.r3_until ~= nil and now < M.r3_until, arrow
    end
    -- The fingertip, seen from the eyes: how far it went to the right and up since R3 went down. The cross opens
    -- around it, so the finger points at the slots.
    local P, okh, h = M.pose, pcall(M.fingertip or M.right_hand)
    local side, up = 0, 0
    if okh and h and P then
        local d = { h[1] - P.x, h[2] - P.y, h[3] - P.z }
        local v = { d[1] * P.rx + d[3] * P.rz, d[2], d[1] * P.fx + d[3] * P.fz }    -- in the game camera's axes
        k.a = k.a or v
        local l = math.sqrt(k.a[1] ^ 2 + k.a[3] ^ 2)
        if l > 0.05 then side = ((v[1] - k.a[1]) * k.a[3] - (v[3] - k.a[3]) * k.a[1]) / l end
        up = v[2] - k.a[2]
    end
    local was = k.dir
    k.stick = four_way(rx, ry, k.stick, 0.6, 0.35)
    if k.stick then k.last, k.last_at = k.stick, now end
    k.hand = four_way(side, up, k.hand, 0.06, 0.045)
    -- A stick springs back while R3 is let go, so its direction counts a moment longer.
    k.dir = k.stick or k.last_at and now - k.last_at < 0.25 and k.last or k.hand
    if k.dir and k.dir ~= was then pcall(function() vrmod:trigger_haptic_vibration(0, 0.03, 160, 0.8, vrmod:get_right_joystick()) end) end
    return 0, 0, false, arrow
end
-- Opens the game's weapon cross while the picker is held (all four slots, also out of combat) and puts the option back.
function M.pick_show()
    if M.cfg.native_pad and _G.pvn and pvn.pick_show then pvn.pick_show(M); return end
    local on = M.pick and not M.pick.off and not M.pick.done and os.clock() - M.pick.at > 0.12
    M.pick_open = on and true or false
    if not on and M.slots_was == nil then return end
    local gm = sdk.get_managed_singleton("app.GuiManager")
    if on then
        if M.slots_was == nil then M.slots_was = gm:call("get_IsAlwaysOpenWeaponHudSubSlotOption") and true or false end
        gm:call("set_IsAlwaysOpenWeaponHudSubSlotOption", true)
        sdk.get_managed_singleton("app.HudManager"):call("requestOpenHudStageNoBattle")
    else
        gm:call("set_IsAlwaysOpenWeaponHudSubSlotOption", M.slots_was); M.slots_was = nil
    end
end

-- The weapon cross paints the equipped slot blue (its cursor panel in SELECT). While the picker is open the blue
-- follows the finger instead; the game's own states come back when the finger is in the middle or R3 is let go.
local CURSOR = { up = 0, right = 1, left = 2, down = 3 }
function M.pick_paint(cross)                                -- app.gui.ui2070
    if M.cfg.native_pad and _G.pvn and pvn.pick_paint then pvn.pick_paint(cross:get_address(), M); return end
    local want = M.pick_open and M.pick and CURSOR[M.pick.dir or ""] or nil
    if not want and not M.pick_was then return end
    local list = cross:get_field("_CursorPanelList")
    M.pick_was = M.pick_was or {}
    for i = 0, 3 do
        local c = list:call("get_Item", i)
        local is = c:call("get_PlayState")
        local to = M.pick_was[i]
        if want then
            if to == nil then M.pick_was[i] = is end
            to = i == want and "SELECT" or "DEFAULT"
        end
        if to and is ~= to then c:call("set_PlayState", to) end
    end
    if not want then M.pick_was = nil end
    M.paint_n = (M.paint_n or 0) + 1
end

-- True while the game's own camera is running, which stops in every menu.
function M.playing()
    if not M.active then return false end
    local b = sdk.get_managed_singleton("app.CameraSystem"):call("getCameraBlender", 0):get_field("_BusyCameraController")
    local n = b and b:get_field("_LastUpdateInputAndCameraObjectRotationFrameCount")
    local f = sdk.call_native_func(sdk.get_native_singleton("via.Application"), sdk.find_type_definition("via.Application"), "get_FrameCount")
    return n ~= nil and f - n <= 5
end

function M.update_pad()
    if M.cfg.native_pad and _G.pvn and pvn.pad then
        local ok, done = pcall(pvn.pad, M)
        if not ok then M.native_err = tostring(done) elseif done then return end
    end
    local q = M.read_quest()
    if q then
        -- Y + B opens and closes our own menu. While it is open (and until the buttons are let go) the game gets nothing.
        local both = q.Y and q.B and not q.mod
        if both and not M.combo then M.menu_open = not M.menu_open end
        if both then M.combo = true elseif M.combo and not (q.Y or q.B or q.A) then M.combo = false end
        if M.menu_open then M.menu_input(q) end
        M.a_prev, M.b_prev = q.A, q.B
    end
    if q and (M.menu_open or M.combo) and M.cfg.quest then q = {} end
    if not M.cfg.quest then q = nil end
    if not q then M.pick = nil end                      -- controllers asleep: forget a half made weapon choice
    if not q and (M.pad_prev or 0) == 0 and not M.mod_t and not M.stick then return end
    if q then
        M.quest_t = os.clock()
        local okm, em = pcall(M.force_pad_mode)
        if not okm then M.mode_err = tostring(em) end
    end
    q = q or {}
    local bits, rx, ry = 0, q.rx or 0, q.ry or 0
    local function add(on, name) if on then bits = bits | PAD[name] end end
    local now = os.clock()
    if q.mod and not M.mod_t then M.mod_t, M.chord = now, false end
    -- Menu button: wait a moment so that grip and button pressed together count as Select.
    if q.menu and not M.menu_prev then M.menu_at = now end
    M.menu_prev = q.menu
    if M.menu_at and now - M.menu_at >= 0.1 then
        M.menu_at = nil
        if q.mod then M.select_until, M.chord = now + 0.12, true else M.start_until = now + 0.12 end
    end
    add(M.start_until and now < M.start_until, "start")
    add(M.select_until and now < M.select_until, "select")
    M.aim_held = q.LT and true or false
    local r3, arrow
    rx, ry, r3, arrow = M.pick_weapon(q, rx, ry, now)
    add(arrow, arrow)
    local ring = M.ring_at and now - M.ring_at < 0.3        -- door lock (ui3500) instead of the grid
    local touching = M.cfg.hack_touch and q.mod and q.LT and (ring or M.grid_at and now - M.grid_at < 0.3)
    M.touch_mode = touching and true or false
    if not touching then M.step_btn = nil end
    local okc, ec = pcall(M.hack_pace, touching and not ring)
    if not okc then M.pace_err = tostring(ec) end
    if touching then
        M.chord = true                                  -- letting the grip go must not count as a short press
        -- Press until the cursor moves (or 0.06 s), let go for a moment, then the next square.
        if M.step_btn then
            local moved = M.cell ~= M.step_from
            if moved or now >= M.step_until then
                M.step_btn, M.step_next = nil, now + (moved and 0.012 or 0.03)
            end
        elseif M.finger_dir and now >= (M.step_next or 0) then
            M.step_btn, M.step_from, M.step_until = M.finger_dir, M.cell, now + 0.06
        end
        if M.step_btn then add(true, M.step_btn) end
        if ring and M.ring_tap and now < M.ring_tap.till then add(true, M.ring_tap.btn) end
        for _, n in ipairs({ "A", "B", "X", "Y" }) do add(q[n], n) end
    elseif q.mod then
        if not M.playing() then
            add(ry > 0.6, "up"); add(ry < -0.6, "down"); add(rx < -0.6, "left"); add(rx > 0.6, "right")
            rx, ry = 0, 0
        end
        add(q.Y, "start"); add(q.X, "select")
        if bits ~= 0 then M.chord = true end
    else
        -- A button still held from a left grip combination must not act on its own.
        if M.chord and (q.X or q.Y) then q.X, q.Y = false, false
        elseif M.chord and not M.mod_t then M.chord = false end
        for _, n in ipairs({ "A", "B", "X", "Y" }) do add(q[n], n) end
        if M.mod_t then
            if not M.chord and now - M.mod_t < 0.35 and not M.playing() then M.lb_until = now + 0.12 end  -- menus
            M.mod_t = nil
        end
    end
    add(q.mod and q.A and not touching, "A"); add(q.mod and q.B and not touching, "B")
    add(M.lb_until and now < M.lb_until, "LB")
    add(q.mod and not touching and M.playing(), "LB")       -- in game the left grip is LB itself, held as long as it is
    for _, n in ipairs({ "LT", "RT", "RB", "L3" }) do add(q[n], n) end
    add(r3, "R3")
    -- A real pad also reports its sticks as virtual buttons (EmuL/EmuR); the menus are moved by those.
    -- Pressed at 0.5, let go at 0.35, and a held direction wins ties, so a trembling stick never counts twice.
    M.virtual = M.virtual or {}
    local function virtual(id, x, y, up, right, down, left)
        local l, was = math.sqrt(x * x + y * y), M.virtual[id]
        if l < (was and 0.35 or 0.5) then M.virtual[id] = nil; return end
        local ax, ay = math.abs(x), math.abs(y)
        local upright = ay >= ax
        if was == up or was == down then upright = ay * 1.3 >= ax elseif was then upright = ay >= ax * 1.3 end
        local bit = upright and (y > 0 and up or down) or not upright and (x > 0 and right or left)
        M.virtual[id] = bit
        bits = bits | bit
    end
    -- With a real pad connected the game makes these buttons itself from the sticks written below; sending both
    -- moved a menu two rows per push.
    local gp, td, done = sdk.get_native_singleton("via.hid.GamePad"), sdk.find_type_definition("via.hid.GamePad")
    local real = sdk.call_native_func(gp, td, "getConnectingDevicesCount") > 0
    if real then M.virtual = {}
    else
        virtual("L", q.lx or 0, q.ly or 0, 0x100000, 0x200000, 0x400000, 0x800000)
        virtual("R", rx, ry, 0x1000000, 0x2000000, 0x4000000, 0x8000000)
    end
    local prev = M.pad_prev or 0
    M.pad_prev = bits
    -- In menus a held direction repeats, as on a real pad: after 0.4 s, then every 0.1 s. Never while playing.
    local dir, rep = bits & (0x0FF00000 | PAD.up | PAD.down | PAD.left | PAD.right), 0
    -- A stalled game (turning DLSS on stutters for a second or two) is not a held stick.
    -- Only the time of normal frames counts: what a frame takes beyond 25 ms pushes the repeat back.
    local late = math.max(0, now - (M.pad_seen or now) - 0.025)
    M.pad_seen = now
    if dir == 0 or dir ~= M.rep_dir then M.rep_dir, M.rep_at = dir, now + 0.4
    else M.rep_at = M.rep_at + late end
    if dir ~= 0 and now >= M.rep_at then
        M.rep_at = now + 0.1
        local okp, playing = pcall(M.playing)
        if okp and not playing then rep = dir; M.rep_n = (M.rep_n or 0) + 1 elseif not okp then M.rep_err = tostring(playing) end
    end
    -- A real pad reports a new press in ButtonRepeat too, and the game's menus change a value left and right only by
    -- that: without it a short push moved up and down but never sideways.
    local fresh = dir & ~prev
    if fresh ~= 0 then
        local okp, playing = pcall(M.playing)
        if okp and not playing then rep = rep | fresh end
    end
    local lx, ly = q.lx or 0, q.ly or 0
    if ly > 0.3 and ly >= math.abs(lx) then M.fwd_at = now end
    local okw, wx, wy = pcall(M.walk_look, lx, ly)
    if okw then lx, ly = wx, wy else M.walk_err = tostring(wx) end
    -- The game reads both the merged pad and the last real pad used (for example a DualSense). With no real pad
    -- connected the game does not refresh the merged pad, so then every value is written, not added.
    local stick = lx * lx + ly * ly > 0.02 or rx * rx + ry * ry > 0.02
    local devices = { sdk.call_native_func(gp, td, "get_MergedDevice") or false, sdk.call_native_func(gp, td, "get_LastInputDevice") or false }
    for i = 0, sdk.call_native_func(gp, td, "getConnectingDevicesCount") - 1 do
        devices[#devices + 1] = sdk.call_native_func(gp, td, "getConnectingDevices", i) or false
    end
    local written = {}
    for _, d in ipairs(devices) do
        if d and not written[d:get_address()] and d:call("get_Name") ~= "NullDevice" then
            written[d:get_address()] = true
            d:call("set_Button", real and (d:call("get_Button") | bits) or bits)
            d:call("set_ButtonDown", real and (d:call("get_ButtonDown") | (bits & ~prev)) or (bits & ~prev))
            d:call("set_ButtonUp", real and (d:call("get_ButtonUp") | (prev & ~bits)) or (prev & ~bits))
            d:call("set_ButtonRepeat", real and (d:call("get_ButtonRepeat") | rep) or rep)
            if q.LT or not real then d:call("set_AnalogL", q.LT and 1.0 or 0.0) end
            if q.RT or not real then d:call("set_AnalogR", q.RT and 1.0 or 0.0) end
            if lx * lx + ly * ly > 0.02 or not real then
                local v = lx * lx + ly * ly > 0.02 and Vector2f.new(lx, ly) or Vector2f.new(0, 0)
                d:call("set_AxisL", v); d:call("set_RawAxisL", v)
            end
            if rx * rx + ry * ry > 0.02 or not real then
                local v = rx * rx + ry * ry > 0.02 and Vector2f.new(rx, ry) or Vector2f.new(0, 0)
                d:call("set_AxisR", v); d:call("set_RawAxisR", v)
            end
        end
    end
    M.stick = stick
    M.pad_n = (M.pad_n or 0) + 1
end

-- With no gamepad switched on, the game's own input device has no native pad behind it and ignores everything.
-- While the Quest controllers are in use, put the merged pad there.
function M.plug_pad(dev)
    if not M.cfg.quest or not M.quest_t or os.clock() - M.quest_t > 1 then return end
    local n = dev:get_field("_NativeDevice")
    if n and n:call("get_Name") ~= "NullDevice" then return end
    local gp, td = sdk.get_native_singleton("via.hid.GamePad"), sdk.find_type_definition("via.hid.GamePad")
    dev:call("set_NativeDevice", sdk.call_native_func(gp, td, "get_MergedDevice"))
    M.plugged = (M.plugged or 0) + 1
end

-- Training enemies: only the ones the player adds from our menu; the enemies of the level are never touched.
-- Adding brings back, near the player, an enemy of this area that is already dead. When it is removed, the game's
-- record of that dead enemy is put back exactly as it was. Not written to the save (the game marks them Unsavable).
local RECORD = { "_HP", "_IsSpawn", "_DoneSpawn", "_IsCompleteSpawnParam" }
function M.my_mind(at)                                   -- nil: not mine, the game decides
    for _, d in pairs(M.mine or {}) do
        if d.at == at then return not d.ready or M.cfg.enemy_ai == true end
    end
end
function M.enemy_add()
    if not M.active or not M.playing() then M.enemy_note = "feche o menu do jogo" return end
    if not M.mind_hook then
        -- the game decides every frame whether each enemy thinks; we only answer for ours
        M.mind_hook = true
        for _, tn in ipairs({ "app.NpcUpdater", "app.EnemyUpdater" }) do
            local m = sdk.find_type_definition(tn):get_method("updateThinkEnable")
            sdk.hook(m, function(a) thread.get_hook_storage().at = sdk.to_int64(a[2]) end, function(r)
                if not PVR.mine then return r end
                local v = PVR.my_mind(thread.get_hook_storage().at)
                if v == nil then return r end
                return sdk.to_ptr(v and 1 or 0)
            end)
        end
    end
    local me = player_transform():call("get_Position")
    local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
    local all = scene:call("findComponents(System.Type)", sdk.typeof("app.EnemySpawnParamBase"))
    M.mine = M.mine or {}
    local best, near
    for _, sp in pairs(all and all:get_elements() or {}) do
        if not M.mine[sp:get_address()] and sp:call("isDead") and not sp:call("get_isLinkedCharacter") then
            local q = sp:call("get_GameObject"):call("get_Transform"):call("get_Position")
            local d = (q.x - me.x) ^ 2 + (q.z - me.z) ^ 2
            if not near or d < near then best, near = sp, d end
        end
    end
    if not next(M.mine) then M.mine = nil end
    if not best then
        M.enemy_note = "mate um inimigo antes"
        return
    end
    local h, P = M.head_seen, M.pose
    local fx, fz = h and h.f[1] or P.fx, h and h.f[3] or P.fz
    local l = math.sqrt(fx * fx + fz * fz)
    if l < 0.2 then fx, fz, l = P.fx, P.fz, 1 end
    fx, fz = fx / l, fz / l
    -- 2 m ahead, less when there is a wall or something else before that
    local free = M.trace(Vector3f.new(me.x, me.y + 1, me.z), Vector3f.new(me.x + fx * 3, me.y + 1, me.z + fz * 3), 3)
    if free < 1.3 then M.enemy_note = "sem espaco, vire-se" return end
    local dist = math.min(2, free - 0.6)
    local a = math.atan(-fx, -fz) / 2
    local o = sdk.create_instance("app.EnemySpawnOrder"):add_ref()
    o:call("set_IsSpawnPerformance", false)
    -- System.Nullable: the flag first, the value 16 bytes later
    o:write_byte(0x10, 1); o:write_float(0x20, me.x + fx * dist); o:write_float(0x24, me.y + 0.05); o:write_float(0x28, me.z + fz * dist)
    o:write_byte(0x30, 1); o:write_float(0x40, 0); o:write_float(0x44, math.sin(a)); o:write_float(0x48, 0); o:write_float(0x4C, math.cos(a))
    M.mine = M.mine or {}
    local rec, old = best:call("get_CharacterBackup"), {}
    for _, k in ipairs(RECORD) do old[k] = rec:get_field(k) end
    M.mine[best:get_address()] = { sp = best:add_ref(), order = o, old = old, asked = os.clock() }
    best:call("resetState")
    best:call("requestSpawn", o)
    M.enemy_note = "chegando"
end
function M.enemy_remove()
    local n = 0
    for _, d in pairs(M.mine or {}) do
        if not d.gone then
            n, d.gone = n + 1, os.clock()
            if d.c then pcall(function() d.c:call("get_HitPoint"):call("set_Immortal", false) end) end
            pcall(function() d.sp:call("requestKill", d.order) end)      -- its area may be unloaded already
        end
    end
    M.enemy_note = n > 0 and ("removidos: " .. n) or "nenhum seu"
end
local function update_mine(d, now)
    local linked = d.sp:call("get_isLinkedCharacter")
    if d.gone then
        if linked then return true end
        local rec = d.sp:call("get_CharacterBackup")
        for k, v in pairs(d.old) do rec:set_field(k, v) end
        return false
    end
    if not linked then                                   -- not here yet, or the game put it away while out of view
        if d.c then d.c, d.at, d.ready = nil, nil, nil end
        if not d.came and now - d.asked > 8 then M.enemy_remove(); M.enemy_note = "nao veio" end
        return true
    end
    if not d.c then
        local h = d.sp:call("get_linkedCharacterHandle")
        local c = h and h:call("get_Updater")
        if not c then return true end
        d.c, d.at, d.born, d.came = c:add_ref(), c:get_address(), now, true
    end
    if not d.ready then
        -- It is born hidden and without a body, waiting for its first action: it must think until then.
        local body = d.c:call("get_CharacterController"):call("get_Enabled")
        if not body and now - d.born > 2.5 then d.c:call("enableCharacterController") end
        if body and now - d.born > 0.4 then
            sdk.find_type_definition("app.GameObjectExtension"):get_method("requestSetDraw"):call(nil, d.c:call("get_GameObject"), true, 1, nil)
            d.ready, M.enemy_note = true, "pronto"
        end
    end
    if now >= (d.next or 0) then
        d.next = now + 0.25
        local hp = d.c:call("get_HitPoint")
        hp:call("set_Immortal", true)
        local full = hp:call("get_DefaultHitPoint")
        if hp:call("get_CurrentHitPoint") < full * 0.3 then hp:call("set_CurrentHitPoint", full) end
        if d.ready and not M.cfg.enemy_ai then
            -- without a mind it repeats the last order for ever (walking on): order it to stand. Hits, falls and
            -- hacking are other actions and stay as they are.
            local act = d.c:call("get_ActionController"):call("getCurrentActionState", 0, 0)
            local name = act and act:get_type_definition():get_name() or ""
            if name:match("Walk") or name:match("Run") or name:match("Move") or name:match("Rush") then
                local idle = ValueType.new(sdk.find_type_definition("app.NameHash"))
                idle:call(".ctor(System.UInt32)", 3389212796)            -- "Idle"
                d.c:call("get_ActionDriver"):call("requestAction", idle)
            end
        end
    end
    return true
end
function M.update_enemies(now)
    if not M.mine then return end
    for at, d in pairs(M.mine) do
        local ok, keep = pcall(update_mine, d, now)
        if not ok then M.enemy_err = tostring(keep) end
        if not ok or not keep then M.mine[at] = nil end   -- error: its area was unloaded
    end
    if not next(M.mine) then M.mine = nil end
end

-- Infinite health: the game's own flags, plus a refill. Works with or without the headset.
function M.update_health(now)
    if extra("health", now, M) then return end
    if not M.cfg.god and not M.god_on then return end
    if M.cfg.god and M.god_on and now - (M.god_t or 0) < 0.25 then return end
    M.god_t = now
    local cm = sdk.get_managed_singleton("app.CharacterManager")
    local h = cm and cm:call("getPlayerHandle()")
    local go = h and h:call("get_GameObject")
    local up = go and go:call("getComponent(System.Type)", sdk.typeof("app.CharacterUpdater"))
    local hp = up and up:call("get_HitPoint")
    if not hp then return end
    hp:call("set_NoDamage", M.cfg.god)
    hp:call("set_Immortal", M.cfg.god)
    M.god_on = M.cfg.god
    if M.cfg.god and hp:call("get_CurrentHitPoint") < hp:call("get_DefaultHitPoint") then h:call("recoveryHitPointFull") end
end

-- Render size as a percentage of what the headset asks for. The window already has the headset size (+0x60);
-- +0xA0 is what the game renders at.
-- After a load the scene can stay black (only effects and panels show) until the game rebuilds its render targets.
-- A short change of render size forces that, so it is done by itself a few times after each load.
local KICK = 0.3                                                -- seconds at the reduced size
function M.watch_black(now)
    if M.cfg.native_extra and _G.pvn and pvn.black then pvn.black(now, M); return end
    local tr = player_transform()
    local at = tr and tr:get_address() or 0
    if at ~= M.player_at then
        M.player_at = at
        -- Each kick rebuilds the picture three times and freezes the game 0.4 s each. The full series is only for the first
        -- load after the game starts, where the black picture was seen. After that (new area, death) one kick is enough,
        -- hidden behind the dark of the loading screen when there is one.
        M.kicks, M.kick_dark = nil, nil
        if at ~= 0 and M.loaded_once then M.kick_dark = now
        elseif at ~= 0 then M.loaded_once = true; M.kicks = { now + 1, now + 4, now + 9 } end
    end
    if M.kick_dark then
        local f = sdk.get_managed_singleton("app.FadeManager")
        local dark = f and f:call("isCompletedFadeOutAny")
        if dark or now - M.kick_dark > 1 then
            M.kick_dark = nil; M.kicks = { now }
            M.kick_hid = (M.kick_hid or 0) + (dark and 1 or 0)
        end
    end
    if M.cfg.fix_black then M.cfg.fix_black = false; M.kicks = { now } end
    for i = #(M.kicks or {}), 1, -1 do
        if now >= M.kicks[i] then
            table.remove(M.kicks, i)
            M.kick_until = now + KICK; M.kick_n = (M.kick_n or 0) + 1
        end
    end
end

-- A change of render size leaves the HUD layer uncleared (it smears) and the scene black until the engine rebuilds
-- render targets. Restart the upscaler if enabled, or pulse FSR1 (3) briefly when UpscalingAlgorithm is None.
function M.watch_upscaler(now)
    -- Switching to DLSS or DLAA in the game's menu leaves the HUD layer uncleared too (trails): one restart then.
    -- Only the algorithm is watched: the restart itself turns the upscaler off and on. The others need nothing.
    local m = sdk.find_type_definition("via.render.UpscalingInterface"):get_method("getUpscalingAlgorithm")
    local alg = m and m:call(nil)
    if alg ~= M.alg_seen then
        if alg == 1 or alg == 2 then M.up_force = true; M.dlss_n = (M.dlss_n or 0) + 1 end
        M.alg_seen = alg
    end
    if extra("upscaler", now, M) then return end
    local up = sdk.find_type_definition("via.render.UpscalingInterface")
    local get_en, set_en = up:get_method("get_EnableUpscaling"), up:get_method("set_EnableUpscaling")
    local get_alg, set_alg = up:get_method("getUpscalingAlgorithm"), up:get_method("setUpscalingAlgorithm")
    -- The first change, right after the game opens, counts too: without it the title screen stays smeared and black.
    -- The game can also put its own size back, and ours is written again; not more than one restart in 5 s for that.
    if M.res ~= M.res_seen or M.up_force or (M.res_wrote and now - (M.up_last or -9) > 5) then
        M.up_at, M.up_last, M.res_seen, M.res_wrote, M.up_force = now + 0.3, now, M.res, nil, nil
    end
    if M.up_off then
        M.up_frames = (M.up_frames or 0) + 1
        if now >= M.up_off + 0.3 and M.up_frames >= 3 then
            if M.up_pulse then
                set_en:call(nil, false)
                if set_alg then set_alg:call(nil, M.up_orig_alg or 0) end
            else
                set_en:call(nil, true)
            end
            M.up_off, M.up_frames, M.up_pulse, M.up_orig_alg = nil, nil, nil, nil
            M.up_n = (M.up_n or 0) + 1
        end
    elseif M.up_at and now >= M.up_at then
        if get_en:call(nil) then
            M.up_at, M.up_off, M.up_frames, M.up_pulse = nil, now, 0, false
            set_en:call(nil, false)
        elseif get_alg and set_alg then
            local alg = get_alg:call(nil)
            if alg == 0 or now >= M.up_at + 2.0 then
                M.up_at, M.up_off, M.up_frames, M.up_pulse, M.up_orig_alg = nil, now, 0, true, alg
                set_alg:call(nil, 3) -- FSR1
                set_en:call(nil, true)
            end
        end
    end
end

-- The frosted glass behind the HUD panels (via.gui.BlurFilter) reads uncleared memory when the picture is drawn
-- smaller than the headset (res_scale): bright coloured blocks, changing with time. Hidden, one GUI a frame.
local function blur_walk(e, hide, depth)
    while e do
        if e:get_type_definition():get_name() == "BlurFilter" then
            if e:call("get_ForceInvisible") ~= hide then e:call("set_ForceInvisible", hide) end
        elseif depth < 14 then
            local c = e:call("get_Child")
            if c then blur_walk(c, hide, depth + 1) end
        end
        e = depth > 0 and e:call("get_Next") or nil
    end
end
local function blur_guis()
    local list = {}      -- a plain table: table.remove does nothing on the engine's own array
    local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene")
    for _, c in pairs(scene and scene:call("findComponents(System.Type)", sdk.typeof("via.gui.GUI")):get_elements() or {}) do
        list[#list + 1] = c
    end
    return list
end
-- No list of the hidden pieces is kept: it would hold on to panels the game has thrown away.
function M.hide_blur(now)
    local function one(g, hide)
        local v = g:call("get_View")
        if v then blur_walk(v, hide, 0) end
    end
    if not M.cfg.hud_no_blur then
        if M.blur_hid then
            for _, g in ipairs(blur_guis()) do pcall(one, g, false) end
            M.blur_hid, M.blur_q = nil, nil
        end
        return
    end
    M.blur_hid = true
    local g = M.blur_q and table.remove(M.blur_q)
    if g then
        pcall(function()
            if g:call("get_Enabled") and g:call("get_GameObject"):call("get_Draw") then one(g, true) end
        end)
    elseif now - (M.t_blur or 0) >= 1 then
        M.t_blur = now
        M.blur_q = blur_guis()
    end
end

function M.apply_res()
    if not vrmod or not vrmod:is_hmd_active() then return end
    if extra("res", M) then return end
    if not vrmod or not vrmod:is_hmd_active() then return end
    local view = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_MainView")
    -- The window is a native object with no script accessor: SceneView +0x10.
    local addr = view and view:read_qword(0x10)
    if not addr or addr == 0 then return end
    local vec2, uint2 = sdk.find_type_definition("via.vec2"), sdk.find_type_definition("via.Uint2")
    local hmd, cur, full = sdk.to_ptr(addr + 0x60), sdk.to_ptr(addr + 0xA0), sdk.to_ptr(addr + 0xA8)
    local w, h = sdk.get_native_field(hmd, uint2, "x"), sdk.get_native_field(hmd, uint2, "y")
    if not w or w < 320 or w > 8192 or h < 320 or h > 8192 then return end
    if sdk.get_native_field(full, vec2, "x") ~= w or sdk.get_native_field(full, vec2, "y") ~= h then return end
    M.hmd_w, M.hmd_h = w, h
    local k = math.max(50, math.min(100, M.cfg.res_scale)) / 100
    if M.kick_until and os.clock() < M.kick_until then k = k * 0.95 end
    local tw, th = math.floor(w * k + 0.5), math.floor(h * k + 0.5)
    if sdk.get_native_field(cur, vec2, "x") ~= tw or sdk.get_native_field(cur, vec2, "y") ~= th then
        sdk.set_native_field(cur, vec2, "x", tw); sdk.set_native_field(cur, vec2, "y", th)
        M.res_wrote = true
    end
    M.res = tw .. "x" .. th
end

-- Security lasers (sm32_037_10/20, sm90_200_00, sm90_200_20): individual beams can die (IsFinished/IsFinishedFromKillAll)
-- while the laser keeps hurting. If any beam of an active laser dies, clean up surviving beams and re-light via the game.
-- After a trip the game brings back the enemies of the previous place, whose floor is not loaded, and they fall for ever.
-- Such an enemy is put back where it was and frozen until there is a floor under it. Only while visiting, only far from
-- the player, and only with no floor: jumps, falls and fights near the player stay as the game made them.
-- Frozen with the game's own "do not update" layers: 30 is ours, the game keeps its reserve in 11 and births in 0.
function M.fall_hold(e, on)
    sdk.find_type_definition("app.GameObjectExtension"):get_method("requestSetUpdate"):call(nil, e.c:call("get_GameObject"), not on, 0x40000000, nil)
    e.held = on or nil
end
function M.fall_free()
    if _G.pvn and pvn.fall_free then pvn.fall_free() end
    for _, e in pairs(M.falls or {}) do
        if e.held then pcall(M.fall_hold, e, false) end
    end
    M.falls = nil
end
function M.update_falls(now)
    if M.cfg.native_extra and _G.pvn and pvn.falls then pvn.falls(now, M); return end
    if not M.cfg.visit or not M.active then                                 -- loading: the game reuses the bodies
        if M.falls then M.fall_free() end
        return
    end
    if now - (M.fall_t or 0) < 0.5 or not M.playing() then return end
    M.fall_t = now
    local seen, keep = M.falls or {}, {}
    local me = player_transform():call("get_Position")
    local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
    local all = scene and scene:call("findComponents(System.Type)", sdk.typeof("app.EnemyUpdater"))
    for _, c in pairs(all and all:get_elements() or {}) do
        local go = c:call("get_GameObject")
        local tr = go:call("get_Transform")
        local q = tr:call("get_Position")
        local at = c:get_address()
        local e = seen[at]
        -- moved far at once or put away by the game: the same body is used for another enemy later
        local other = e and ((q.x - e.x) ^ 2 + (q.z - e.z) ^ 2 > 100 or not go:call("get_Draw"))
        if other then
            if e.held then M.fall_hold(e, false) end
            e = nil
        end
        if (e and e.held) or (go:call("get_Update") and (q.x ~= 0 or q.z ~= 0)) then  -- the others wait in the reserve
            e = e or { c = c:add_ref(), x = q.x, y = q.y, z = q.z }
            keep[at] = e
            local far = (q.x - me.x) ^ 2 + (q.z - me.z) ^ 2 > 1600
            local low = q.y < e.y - 0.3
            if e.held or (far and low) then
                local down = M.trace(Vector3f.new(e.x, e.y + 1, e.z), Vector3f.new(e.x, e.y - 9, e.z), 10, "^ch")
                local floor = down < 10
                if floor and e.held then
                    -- it was caught a little below its place: never let it go inside the floor
                    tr:call("set_Position", Vector3f.new(e.x, math.max(e.y, e.y + 1 - down + 0.02), e.z))
                    M.fall_hold(e, false)
                    M.fall_back = (M.fall_back or 0) + 1
                elseif floor then e.x, e.y, e.z = q.x, q.y, q.z             -- it went down by itself
                elseif not e.held and q.y < e.y - 1.5 then
                    M.fall_hold(e, true)
                    tr:call("set_Position", Vector3f.new(e.x, e.y, e.z))
                    M.fall_n = (M.fall_n or 0) + 1
                end
            else e.x, e.y, e.z = q.x, q.y, q.z end
        end
    end
    M.falls = keep
end
local LASER_TYPES = {
    { "app.sm32_037_10ObjectBehavior", "putLaser" },
    { "app.sm90_200_00",               "turnOnLaser" },
    { "app.sm90_200_20",               "putLaser" },
}
function M.update_lasers(now)
    if extra("lasers", now, M) then return end
    if now - (M.laser_t or 0) < 0.5 then return end
    M.laser_t = now
    M.laser_try = M.laser_try or {}
    if not M.laser_cache or now - (M.laser_scan or -10) >= 5.0 then
        M.laser_scan = now
        M.laser_cache = {}
        local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
        if scene then
            for _, spec in ipairs(LASER_TYPES) do
                local ty = sdk.typeof(spec[1])
                local all = ty and scene:call("findComponents(System.Type)", ty)
                for _, b in pairs(all and all:get_elements() or {}) do
                    table.insert(M.laser_cache, { b = b:add_ref(), light = spec[2] })
                end
            end
        end
    end
    for idx = #M.laser_cache, 1, -1 do
        local entry = M.laser_cache[idx]
        local b = entry.b
        local okv, alive = pcall(function() return b:call("get_Valid") end)
        if not okv or not alive then
            table.remove(M.laser_cache, idx)
        else
            local go = b:call("get_GameObject")
            local e = go and go:call("get_Draw") and go:call("get_Update")
                and b:get_field("_IsRegisterAttack") and b:get_field("_IsRequestedEffect") and b:get_field("_EffectContainers")
            local sz = e and e:get_size() or 0
            local any_dead = false
            for i = 0, sz - 1 do
                local k = e:get_element(i)
                if not k or k:get_field("IsFinished") or k:get_field("IsFinishedFromKillAll") then any_dead = true break end
            end
            if any_dead then
                local at = b:get_address()
                local tries = M.laser_try[at]
                if tries and now - tries.t > 12 then tries, M.laser_try[at] = nil, nil end
                if not tries or (now - tries.t >= 1.5 and tries.n < 5) then
                    M.laser_try[at] = { n = (tries and tries.n or 0) + 1, t = now }
                    -- Clean up surviving beams first so putLaser/turnOnLaser does not leak or double them.
                    for i = 0, sz - 1 do
                        local k = e:get_element(i)
                        if k and not k:get_field("IsFinished") then pcall(function() k:call("killAll") end) end
                    end
                    b:set_field("_IsRequestedEffect", false)
                    b:call(entry.light)
                    M.laser_n = (M.laser_n or 0) + 1
                end
            end
        end
    end
end

-- Hide the item/resource RTT HUD panel (ui2120Gui) on layer 30 (0x40000000) to save ~2.5-3 ms of CPU/DelayJobWait.
function M.update_ui2120(now)
    if M.cfg.native_extra and _G.pvn and pvn.ui2120 then pvn.ui2120(now, M); return end
    local want = M.cfg.hide_ui2120 and true or false
    if M.ui2120_go then
        local ok, alive = pcall(function() return M.ui2120_go:call("get_Valid") end)
        if not ok or not alive then M.ui2120_go, M.ui2120_state = nil, nil end
    end
    if not M.ui2120_go then
        if now - (M.ui2120_t or 0) < 1.0 then return end
        M.ui2120_t = now
        local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
        local guis = scene and scene:call("findComponents(System.Type)", sdk.typeof("via.gui.GUI"))
        for _, g in ipairs(guis and guis:get_elements() or {}) do
            local go = g:call("get_GameObject")
            if go and go:call("get_Name") == "ui2120Gui" then M.ui2120_go = go:add_ref(); break end
        end
    end
    if M.ui2120_go and M.ui2120_state ~= want then
        local ext = sdk.find_type_definition("app.GameObjectExtension"):get_method("requestSetDraw")
        if ext then ext:call(nil, M.ui2120_go, not want, 0x40000000, nil) end
        M.ui2120_state = want
    end
end
function M.restore_ui2120()
    if M.ui2120_go then
        local ok, alive = pcall(function() return M.ui2120_go:call("get_Valid") end)
        if ok and alive then
            local ext = sdk.find_type_definition("app.GameObjectExtension"):get_method("requestSetDraw")
            if ext then ext:call(nil, M.ui2120_go, true, 0x40000000, nil) end
        end
    end
    M.ui2120_go, M.ui2120_state = nil, nil
end

-- Disable the 9 transparent Fade_* GUIs while FadeManager is completely idle (saves ~1.1-1.4 ms/frame in stereo VR).
-- Re-enables all of them on the very same frame any fade starts or while outside normal gameplay.
function M.update_fades(now)
    local fm = M.fade_mgr
    if not fm then fm = sdk.get_managed_singleton("app.FadeManager"); M.fade_mgr = fm end
    local idle = M.cfg.hide_idle_fades and M.playing() and fm ~= nil
        and not fm:call("isFadeAnyBusy") and not fm:call("isCompletedFadeOutAny") and not fm:call("isAnyFadeOut")
    local want_off = idle and true or false
    if M.fade_guis and #M.fade_guis > 0 then
        local ok, alive = pcall(function() return M.fade_guis[1]:call("get_Valid") end)
        if not ok or not alive then M.fade_guis, M.fades_off = nil, nil end
    end
    if not M.fade_guis or #M.fade_guis == 0 then
        if not want_off or now - (M.fade_scan_t or 0) < 2.0 then return end
        M.fade_scan_t = now
        local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
        local guis = scene and scene:call("findComponents(System.Type)", sdk.typeof("via.gui.GUI"))
        local list = {}
        for _, g in ipairs(guis and guis:get_elements() or {}) do
            local go = g:call("get_GameObject")
            local n = go and go:call("get_Name")
            if n and n:find("Fade") then list[#list + 1] = g:add_ref() end
        end
        if #list > 0 then M.fade_guis = list end
    end
    if M.fade_guis and M.fades_off ~= want_off then
        for _, g in ipairs(M.fade_guis) do
            pcall(function() if g:call("get_Valid") then g:call("set_Enabled", not want_off) end end)
        end
        M.fades_off = want_off
    end
end
function M.restore_fades()
    for _, g in ipairs(M.fade_guis or {}) do
        pcall(function() if g:call("get_Valid") then g:call("set_Enabled", true) end end)
    end
    M.fade_guis, M.fades_off = nil, nil
end

-- Dynamic shadow-casting lights far from the player (>14m) or attached to hidden Diana / demo lights cost ~2.3 ms
-- of DelayJobWait on CPU worker threads every stereo frame. Keep shadows only on nearby lights (<11m hysteresis).
local SHADOW_TYPES = { "via.render.SpotLight", "via.render.PointLight", "via.render.AreaLight" }
function M.update_far_shadows(now)
    local want = M.cfg.opt_far_shadows == true and M.playing()
    if not want then
        if M.sh_lights and next(M.sh_lights) then M.restore_far_shadows() end
        return
    end
    if now - (M.sh_tick or 0) < 0.5 then return end
    M.sh_tick = now
    M.sh_lights = M.sh_lights or {}
    local cam = sdk.get_primary_camera()
    local cp = cam and cam:call("get_GameObject"):call("get_Transform"):call("get_Position")
    if not cp then return end
    if now - (M.sh_scan or -10) >= 5.3 then
        M.sh_scan = now
        local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
        if scene then
            for _, tn in ipairs(SHADOW_TYPES) do
                local rt = sdk.typeof(tn)
                if rt then
                    local ok, arr = pcall(function() return scene:call("findComponents(System.Type)", rt) end)
                    for _, l in ipairs(ok and arr and arr:get_elements() or {}) do
                        local addr = l:get_address()
                        if not M.sh_lights[addr] then
                            local ok2, sh = pcall(function() return l:call("get_ShadowEnable") end)
                            if ok2 and sh == true then
                                local go = l:call("get_GameObject")
                                local n = go and go:call("get_Name") or ""
                                M.sh_lights[addr] = { l = l:add_ref(), go = go and go:add_ref(), name = n, off = false }
                            end
                        end
                    end
                end
            end
        end
    end
    local n_off = 0
    for addr, rec in pairs(M.sh_lights) do
        local okv, valid = pcall(function() return rec.l:call("get_Valid") end)
        if not okv or not valid then
            M.sh_lights[addr] = nil
        else
            local okp, pos = pcall(function() return rec.go and rec.go:call("get_Transform"):call("get_Position") end)
            local dist = (okp and pos) and (pos - cp):length() or 999
            local always_off = (M.cfg.hide_partner and rec.name:find("BeautyLight")) or rec.name:find("FinishDemo")
            local should_off = always_off or (rec.off and dist > 11.0) or (not rec.off and dist > 14.0)
            if should_off ~= rec.off then
                pcall(function() rec.l:call("set_ShadowEnable", not should_off) end)
                rec.off = should_off
            end
            if rec.off then n_off = n_off + 1 end
        end
    end
    M.far_sh_off = n_off
end
function M.restore_far_shadows()
    for _, rec in pairs(M.sh_lights or {}) do
        if rec.off then pcall(function() if rec.l:call("get_Valid") then rec.l:call("set_ShadowEnable", true) end end) end
    end
    M.sh_lights, M.sh_scan, M.far_sh_off = nil, nil, 0
end

-- MainCamera keeps post-FX components (VolumetricFog, FXAA, SSR, SSAO, SSS, SoftBloom, DoF, MotionBlur,
-- FakeLensflare, LightShaft) enabled even when turned off in graphics settings, plus ui2121 RTT when ui2120 is hidden.
local DEAD_CAM_FX = {
    VolumetricFog = true, VolumetricFogControl = true, LightShaftFilterControl = true,
    FXAA = true, SSRControl = true, SSAOControl = true, SSSSSControl = true,
    SoftBloom = true, DepthOfField = true, MotionBlur = true, FakeLensflare = true,
}
function M.update_dead_fx(now)
    local want = M.cfg.opt_dead_fx == true and M.playing()
    if not want then
        if M.dead_fx_comps and #M.dead_fx_comps > 0 then M.restore_dead_fx() end
        return
    end
    if now - (M.dfx_tick or 0) < 1.0 then return end
    M.dfx_tick = now
    local cam = sdk.get_primary_camera()
    local cgo = cam and cam:call("get_GameObject")
    local cam_addr = cgo and cgo:get_address() or 0
    if not M.dead_fx_comps or M.dfx_cam ~= cam_addr then
        M.restore_dead_fx()
        M.dfx_cam = cam_addr
        M.dead_fx_comps = {}
        if cgo then
            local comps = cgo:call("get_Components")
            for _, c in ipairs(comps and comps:get_elements() or {}) do
                local s = c:get_type_definition():get_full_name():gsub("^via%.render%.", "")
                if DEAD_CAM_FX[s] then
                    local ok, en = pcall(function() return c:call("get_Enabled") end)
                    if ok and en == true then
                        table.insert(M.dead_fx_comps, c:add_ref())
                    end
                end
            end
        end
        if M.cfg.hide_ui2120 then
            local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
            local rtos = scene and scene:call("findComponents(System.Type)", sdk.typeof("via.render.RenderTargetOperator"))
            for _, r in ipairs(rtos and rtos:get_elements() or {}) do
                local rgo = r:call("get_GameObject")
                if rgo and rgo:call("get_Name") == "ui2121" and r:call("get_Enabled") then
                    table.insert(M.dead_fx_comps, r:add_ref())
                end
            end
        end
    end
    for _, c in ipairs(M.dead_fx_comps) do
        pcall(function() if c:call("get_Valid") and c:call("get_Enabled") then c:call("set_Enabled", false) end end)
    end
    M.dead_fx_n = #M.dead_fx_comps
end
function M.restore_dead_fx()
    for _, c in ipairs(M.dead_fx_comps or {}) do
        pcall(function() if c:call("get_Valid") then c:call("set_Enabled", true) end end)
    end
    M.dead_fx_comps, M.dfx_cam, M.dead_fx_n = nil, nil, 0
end

-- Disable GI VolumeOccludee proxies while playing (saves ~0.5-0.7 ms of WaitRendering / DelayJobWait).
function M.update_vol_occl(now)
    local want = M.cfg.opt_vol_occl == true and M.playing()
    if not want then
        if M.vol_occl_map and next(M.vol_occl_map) then M.restore_vol_occl() end
        return
    end
    if now - (M.vo_scan or -10) < 5.7 then return end
    M.vo_scan = now
    M.vol_occl_map = M.vol_occl_map or {}
    local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
    local rt = sdk.typeof("via.render.VolumeOccludee")
    if not scene or not rt then return end
    local ok, arr = pcall(function() return scene:call("findComponents(System.Type)", rt) end)
    local n = 0
    for _, o in ipairs(ok and arr and arr:get_elements() or {}) do
        local addr = o:get_address()
        if not M.vol_occl_map[addr] then
            local ok2, en = pcall(function() return o:call("get_Enabled") end)
            if ok2 and en == true then
                pcall(function() o:call("set_Enabled", false) end)
                M.vol_occl_map[addr] = o:add_ref()
            end
        end
    end
    for addr, o in pairs(M.vol_occl_map) do
        local okv, v = pcall(function() return o:call("get_Valid") end)
        if not okv or not v then M.vol_occl_map[addr] = nil else n = n + 1 end
    end
    M.vol_occl_n = n
end
function M.restore_vol_occl()
    for _, o in pairs(M.vol_occl_map or {}) do
        pcall(function() if o:call("get_Valid") then o:call("set_Enabled", true) end end)
    end
    M.vol_occl_map, M.vo_scan, M.vol_occl_n = nil, nil, 0
end

-- True from the hit that brings the player's life to 0 until the player is alive again.
function M.dead(tr)
    if not M.life or M.life.at ~= tr:get_address() then
        local up = tr:call("get_GameObject"):call("getComponent(System.Type)", sdk.typeof("app.CharacterUpdater"))
        local hp = up and up:call("get_HitPoint")
        M.life = hp and { at = tr:get_address(), hp = hp:add_ref() }
    end
    return M.life ~= nil and M.life.hp:call("get_CurrentHitPoint") <= 0
end

-- Death: the body falls, the view stays where it was, level and looking the same way (the headset still turns freely).
-- Falling with the body makes the player sick. Returns true while it holds.
function M.hold_view(tr, ctr)
    do
        local did, held = extra("hold_view", tr:get_address(), ctr:get_address(), M)
        if did then return held end
    end
    local ok, dead = pcall(M.dead, tr)
    if not ok then M.hold_err = tostring(dead); M.life = nil end
    if not ok or not dead then M.fallen = nil return false end
    if not M.fallen then
        if not M.active or not M.pose then return false end
        M.fallen = M.pose
    end
    local h = M.fallen
    local yaw = math.atan(-h.fx, -h.fz)
    local joint = ctr:call("get_Joints"):get_element(0)
    joint:call("set_Position", Vector3f.new(h.x, h.y, h.z))
    joint:call("set_Rotation", Quaternion.new(math.cos(yaw / 2), 0, math.sin(yaw / 2), 0))
    M.pose = h
    M.hold_n = (M.hold_n or 0) + 1
    return true
end

-- Cameras of the game itself (shelter menus, talks, special moves, scenes): they look down or up and tilt, which in the
-- headset makes the whole floor lean. Only their direction is kept, level. The height becomes that of Hugh's eyes, except
-- in scenes (their shots are framed anywhere) and when the camera is far from Hugh.
M.fw_back, M.fw_right, M.fw_turn = 0.40, 0.25, 12          -- metres, metres, degrees (to the left)
function M.level_view(tr, ctr, kind)
    if extra("level", tr:get_address(), ctr:get_address(), kind, M) then return end
    local joint = ctr:call("get_Joints"):get_element(0)
    local z = joint:call("get_AxisZ")
    local x, k = z.x, z.z
    if math.abs(z.y) > 0.97 then                            -- straight down or up: the top of the picture says where it faces
        local y, side = joint:call("get_AxisY"), z.y > 0 and -1 or 1
        x, k = y.x * side, y.z * side
    end
    local yaw = math.atan(x, k)
    joint:call("set_Rotation", Quaternion.new(math.cos(yaw / 2), 0, math.sin(yaw / 2), 0))
    if kind ~= "app.EventCameraController" then
        local p, root = joint:call("get_Position"), tr:call("get_Position")
        if (p.x - root.x) ^ 2 + (p.z - root.z) ^ 2 < 144 and math.abs(p.y - root.y) < 5 then
            local S = M.stand
            p.y = root.y + (S and S.at == tr:get_address() and S.up or 1.65) + M.cfg.up
            joint:call("set_Position", p)
            -- The view before the headset moves it: menus hang here instead of following the head (lock_text).
            local now, sn, cs = os.clock(), math.sin(yaw), math.cos(yaw)
            local flat = { t = now, c = { p.x, p.y, p.z }, r = { cs, 0, -sn }, u = { 0, 1, 0 }, f = { -sn, 0, -cs }, far = 1 }
            -- The firmware updater has its list on the right. On the weapon page the camera puts Hugh there too: the menu
            -- swings to the left, over Diana, and a little further away. It glides, and Hugh swaying does not flip it.
            if M.fw_at and now - M.fw_at < 0.3 then
                local W = M.swing or { a = 0, t = now }
                local x, z2 = root.x - p.x, root.z - p.z
                local side = math.deg(math.atan(x * flat.r[1] + z2 * flat.r[3], x * flat.f[1] + z2 * flat.f[3]))
                if side > 6 then W.left = true elseif side < 0 then W.left = false end
                W.a = W.a + ((W.left and 1 or 0) - W.a) * (1 - math.exp(-math.min(now - W.t, 0.1) / 0.2))
                W.t, W.side, M.swing = now, side, W
                -- The game's camera is too close there: a step back and to the right, turned a little to the left.
                local R, F, back, right, turn = flat.r, flat.f, M.fw_back * W.a, M.fw_right * W.a, math.rad(M.fw_turn) * W.a
                p.x, p.z = p.x - F[1] * back + R[1] * right, p.z - F[3] * back + R[3] * right
                joint:call("set_Position", p)
                joint:call("set_Rotation", Quaternion.new(math.cos((yaw + turn) / 2), 0, math.sin((yaw + turn) / 2), 0))
                flat.c = { p.x, p.y, p.z }
                local a = math.rad(58) * W.a                -- from the game's own direction, not from the turned one
                local ca, sa = math.cos(a), math.sin(a)
                flat.r = { R[1] * ca + F[1] * sa, 0, R[3] * ca + F[3] * sa }
                flat.f = { F[1] * ca - R[1] * sa, 0, F[3] * ca - R[3] * sa }
                flat.far = 1 + 0.25 * W.a
                -- The list is the right half of the screen, so it was seen at a slant: turn it to the eyes about its own middle.
                local D = M.cfg.text_dist * flat.far
                local X, b = 0.38 * D, math.rad(20) * W.a
                local cb, sb = math.cos(b), math.sin(b)
                R, F = flat.r, flat.f
                local R2, F2 = { R[1] * cb - F[1] * sb, 0, R[3] * cb - F[3] * sb }, { F[1] * cb + R[1] * sb, 0, F[3] * cb + R[3] * sb }
                for i = 1, 3, 2 do flat.c[i] = flat.c[i] + (F[i] - F2[i]) * D + (R[i] - R2[i]) * X end
                flat.r, flat.f = R2, F2
            else M.swing = nil end
            M.flat = flat
        end
    end
    M.flat_n = (M.flat_n or 0) + 1
end

-- The room behind the title screen. On a monitor the camera sees only Hugh and Diana's room; in the headset the screens
-- of the neighbouring rooms show at the sides. Black panels close the room (three walls and a ceiling
-- above the screens), only at this spot of this scene.
-- Positions come from the walls' colliders (ENGINE_MAP/TELAS.md). x1, z1, x2, z2.
local ROOM = { { -20.9, -10.1, -14.0, -6.2 }, { -26.0, 1.7, -14.0, 1.7 }, { -14.0, -6.4, -14.0, 1.8 } }

-- A black box of long x high x thick metres, centred at x, y, z and turned "turn" radians around the vertical.
local function room_panel(x, y, z, turn, long, high, thick)
    M.room_res = M.room_res or {
        sdk.create_resource("via.render.MeshResource", "Light/EmissiveAsset/EmissiveCube.mesh"):add_ref(),
        sdk.create_resource("via.render.MeshMaterialResource", "Light/EmissiveAsset/EmissiveCube_Mat.mdf2"):add_ref(),
    }
    local go = sdk.find_type_definition("via.GameObject"):get_method("create(System.String)"):call(nil, "PragmataVR_Curtain"):add_ref()
    table.insert(M.curtains, go)
    local mesh = go:call("createComponent(System.Type)", sdk.typeof("via.render.Mesh")):add_ref()
    mesh:call("setMesh", M.room_res[1]:create_holder("via.render.MeshResourceHolder"):add_ref())
    mesh:call("set_Material", M.room_res[2]:create_holder("via.render.MeshMaterialResourceHolder"):add_ref())
    local a, unit = turn / 2, 0.0836                        -- the cube of this mesh is 8.36 cm
    local tr = go:call("get_Transform")
    tr:call("set_Position", Vector3f.new(x, y, z))
    tr:call("set_Rotation", Quaternion.new(math.cos(a), 0, math.sin(a), 0))
    tr:call("set_LocalScale", Vector3f.new(long / unit, high / unit, thick / unit))
    -- A lamp mesh: everything that shines or reflects is turned off, so it is plain black.
    for k = 0, mesh:call("getMaterialVariableNum", 0) - 1 do
        local n = mesh:call("getMaterialVariableName", 0, k)
        if n == "BaseColor" or n == "EmissiveColor" then mesh:call("setMaterialFloat4", 0, k, Vector4f.new(0, 0, 0, 1))
        elseif n == "Roughness" then mesh:call("setMaterialFloat", 0, k, 1.0)
        elseif n == "Metallic" or n == "SP_Intensity" or n == "EmissiveIntensity" or n == "EmissiveRate" then mesh:call("setMaterialFloat", 0, k, 0.0) end
    end
end

function M.room_close()
    for _, go in ipairs(M.curtains or {}) do pcall(function() go:call("destroy", go) end) end
    M.curtains = nil
end

function M.room_build()
    M.curtains = {}                                      -- set first: a failure is not retried every half second
    for _, w in ipairs(ROOM) do                          -- walls from y -0.5 to 6.5
        local dx, dz = w[3] - w[1], w[4] - w[2]
        room_panel((w[1] + w[3]) / 2, 3.0, (w[2] + w[4]) / 2, math.atan(-dz, dx), math.sqrt(dx * dx + dz * dz), 7, 0.04)
    end
    room_panel(-19.0, 5.3, -5.0, 0, 16, 0.04, 16)        -- ceiling: hides the ring of lights
    room_panel(-23.0, 6.0, 0.5, 0, 6, 2, 0.04)          -- only above the screens (they end at y 4.97): an L-shaped lamp
end

function M.title_room(now)
    if M.cfg.native_extra and _G.pvn and pvn.title_room then pvn.title_room(now, M); return end
    if now - (M.room_at or 0) < 0.5 then return end
    M.room_at = now
    local here = false
    local hmd_on = vrmod and vrmod:is_hmd_active()
    if hmd_on and not M.boot_recenter then
        M.boot_hmd_at = M.boot_hmd_at or now
        local h = vrmod:get_position(0)
        if (math.abs(h.x) + math.abs(h.y) + math.abs(h.z) > 0.001) or (now - M.boot_hmd_at > 2) then
            M.recenter()
            M.boot_recenter = true
        end
    end
    local cam = hmd_on and sdk.get_primary_camera()
    if cam then
        local c = cam:call("get_GameObject"):call("get_Transform"):call("get_Position")
        if (c.x + 19.69) ^ 2 + (c.y - 1.28) ^ 2 + (c.z + 4.78) ^ 2 < 1 then
            local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene")
            here = scene:call("findGameObject(System.String)", "sm76_042_10") ~= nil
        end
    end
    -- Without a player nothing else recentres, so the view started wherever SteamVR/OpenXR had its origin (seen 1.85 m
    -- above the head: the title menu far below). Recentre when the title screen comes up, once more after fade/upscaler
    -- settle so the fixed title view starts centred in front of the user, and keep watching F9 and desk pickup.
    if here then
        if not M.at_title then
            M.recenter()
            M.title_settled, M.title_since = false, now
            if not M.up_off and now - (M.up_last or -9) > 2 then M.up_force = true end
        end
        if not M.title_settled then
            local since = M.title_since or now
            local up_busy = M.up_off ~= nil or M.up_at ~= nil or M.up_force == true
            local fm = sdk.get_managed_singleton("app.FadeManager")
            local fading = fm and (fm:call("isFadeAnyBusy") or fm:call("isCompletedFadeOutAny"))
            if (not up_busy and not fading and now - since >= 0.5) or now - since >= 4.0 then
                M.recenter()
                M.title_settled = true
            end
        end
        M.watch_headset(now)
        -- Headset put on after the screen came up (it was recentred on the desk): a head far from the origin for 2 s.
        local h, o = vrmod:get_position(0), vrmod:get_standing_origin()
        if math.abs(h.y - o.y) > 0.25 or (h.x - o.x) ^ 2 + (h.z - o.z) ^ 2 > 0.1225 then
            M.off_at = M.off_at or now
            if now - M.off_at > 2 then M.off_at = nil; M.recenter() end
        else M.off_at = nil end
    else
        M.title_settled, M.title_since = nil, nil
    end
    M.at_title = here
    here = here and M.cfg.title_room
    if M.curtains and M.curtains[1] then
        local ok, alive = pcall(function() return M.curtains[1]:call("get_Valid") end)
        if not ok or not alive then M.curtains = nil end     -- the game unloaded the scene with them
    end
    if not here then
        if M.curtains then M.room_close() end
    elseif not M.curtains then
        M.room_build()
    end
end

-- Blackout 360° box around the eyes during loading screens so only the loading panel/icon (2D GUI) is visible
-- and zero 3D world geometry being streamed/loaded leaks around it. Destroyed immediately once loading finishes.
local LOAD_FACES = {
    {  0.00,  0.00,  0.25, 0.60, 0.60, 0.02 },
    {  0.00,  0.00, -0.25, 0.60, 0.60, 0.02 },
    {  0.25,  0.00,  0.00, 0.02, 0.60, 0.60 },
    { -0.25,  0.00,  0.00, 0.02, 0.60, 0.60 },
    {  0.00,  0.25,  0.00, 0.60, 0.02, 0.60 },
    {  0.00, -0.25,  0.00, 0.60, 0.02, 0.60 },
}

local function eye_center(cam)
    local ok, v = pcall(function() return cam:call("get_ViewMatrix") end)
    if ok and v then
        local v0, v1, v2, v3 = v[0], v[1], v[2], v[3]
        local rx, ry, rz = v0.x, v1.x, v2.x
        local ux, uy, uz = v0.y, v1.y, v2.y
        local bx, by, bz = v0.z, v1.z, v2.z
        local x, y, z = v3.x, v3.y, v3.z
        local cx = -(rx * x + ux * y + bx * z)
        local cy = -(ry * x + uy * y + by * z)
        local cz = -(rz * x + uz * y + bz * z)
        if cx == cx and cy == cy and cz == cz then return cx, cy, cz end
    end
    local tr = cam:call("get_GameObject"):call("get_Transform")
    local p = tr and tr:call("get_Position")
    if p then return p.x, p.y, p.z end
end

function M.load_box_close()
    for _, item in ipairs(M.load_box or {}) do pcall(function() item.go:call("destroy", item.go) end) end
    M.load_box = nil
end

function M.load_box_move()
    if not M.load_box then return end
    local cam = sdk.get_primary_camera()
    if not cam then return end
    local cx, cy, cz = eye_center(cam)
    if not cx then return end
    for i, item in ipairs(M.load_box) do
        local f = LOAD_FACES[i]
        item.tr:call("set_Position", Vector3f.new(cx + f[1], cy + f[2], cz + f[3]))
    end
end

function M.load_box_open()
    M.load_box = {}
    M.room_res = M.room_res or {
        sdk.create_resource("via.render.MeshResource", "Light/EmissiveAsset/EmissiveCube.mesh"):add_ref(),
        sdk.create_resource("via.render.MeshMaterialResource", "Light/EmissiveAsset/EmissiveCube_Mat.mdf2"):add_ref(),
    }
    local create_go = sdk.find_type_definition("via.GameObject"):get_method("create(System.String)")
    local mesh_t = sdk.typeof("via.render.Mesh")
    local unit = 0.0836
    local cam = sdk.get_primary_camera()
    local cx, cy, cz = 0, 0, 0
    if cam then
        local x, y, z = eye_center(cam)
        if x then cx, cy, cz = x, y, z end
    end
    for i, f in ipairs(LOAD_FACES) do
        local go = create_go:call(nil, "PragmataVR_LoadBox_" .. i):add_ref()
        local mesh = go:call("createComponent(System.Type)", mesh_t):add_ref()
        mesh:call("setMesh", M.room_res[1]:create_holder("via.render.MeshResourceHolder"):add_ref())
        mesh:call("set_Material", M.room_res[2]:create_holder("via.render.MeshMaterialResourceHolder"):add_ref())
        local tr = go:call("get_Transform"):add_ref()
        tr:call("set_Position", Vector3f.new(cx + f[1], cy + f[2], cz + f[3]))
        tr:call("set_Rotation", Quaternion.new(1, 0, 0, 0))
        tr:call("set_LocalScale", Vector3f.new(f[4] / unit, f[5] / unit, f[6] / unit))
        for k = 0, mesh:call("getMaterialVariableNum", 0) - 1 do
            local n = mesh:call("getMaterialVariableName", 0, k)
            if n == "BaseColor" or n == "EmissiveColor" then mesh:call("setMaterialFloat4", 0, k, Vector4f.new(0, 0, 0, 1))
            elseif n == "Roughness" then mesh:call("setMaterialFloat", 0, k, 1.0)
            elseif n == "Metallic" or n == "SP_Intensity" or n == "EmissiveIntensity" or n == "EmissiveRate" then mesh:call("setMaterialFloat", 0, k, 0.0) end
        end
        M.load_box[i] = { go = go, tr = tr }
    end
end

function M.is_loading(now)
    if M.at_title then return false end
    local gm = M.load_gm
    if not gm then gm = sdk.get_managed_singleton("app.GuiManager"); M.load_gm = gm end
    if gm then
        local lvl = gm:get_field("_CurrentInputLevel")
        if lvl == 327 then return true end                  -- LoadScreen (tips / waiting for A)
        if lvl == 303 then return false end                 -- Title screen
    end
    -- Check ui0210Gui (loading screen with icon / progress / tips)
    if M.ui0210_go then
        local ok, alive = pcall(function() return M.ui0210_go:call("get_Valid") end)
        if not ok or not alive then M.ui0210_go, M.ui0210_gui = nil, nil end
    end
    if not M.ui0210_go and now - (M.ui0210_scan or 0) >= 1.0 then
        M.ui0210_scan = now
        local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene")
        local go = scene and scene:call("findGameObject(System.String)", "ui0210Gui")
        if go then
            M.ui0210_go = go:add_ref()
            local g = go:call("getComponent(System.Type)", sdk.typeof("via.gui.GUI"))
            if g then M.ui0210_gui = g:add_ref() end
        end
    end
    if M.ui0210_go and M.ui0210_go:call("get_Draw") and (not M.ui0210_gui or M.ui0210_gui:call("get_Enabled")) then
        return true
    end
    -- Engine loading flags: only when NOT in normal active gameplay (so background corridor streaming never blacks out play)
    if not M.active or not M.playing() then
        local slm = M.load_slm
        if not slm then slm = sdk.get_managed_singleton("app.SystemLoadingManager"); M.load_slm = slm end
        if slm and not slm:call("get_IsAllLoaded") then return true end
        local ch = M.load_ch
        if not ch then ch = sdk.get_managed_singleton("app.ChapterManager"); M.load_ch = ch end
        if ch and ch:get_field("_IsLoaded") == false then return true end
    end
    return false
end

function M.update_load_screen(now)
    if not M.cfg.black_load or not vrmod or not vrmod:is_hmd_active() then
        M.load_active, M.load_end_at = false, nil
        if M.load_box then M.load_box_close() end
        return
    end
    if not M.load_active and M.playing() and now - (M.t_load_chk or 0) < 0.1 then return end
    M.t_load_chk = now
    local loading = M.is_loading(now)
    if loading then
        M.load_active = true
        M.load_end_at = nil
    elseif M.load_active then
        M.load_end_at = M.load_end_at or now
        if now - M.load_end_at >= 0.25 then
            M.load_active, M.load_end_at = false, nil
        end
    end
    if M.load_box and M.load_box[1] then
        local ok, alive = pcall(function() return M.load_box[1].go:call("get_Valid") end)
        if not ok or not alive then M.load_box = nil end    -- scene unloaded during load: rebuild
    end
    if M.load_active then
        if not M.load_box then M.load_box_open()
        else M.load_box_move() end
    elseif M.load_box then
        M.load_box_close()
    end
end

-- CPU-gated affinity optimization: delegates to C++ pvn.cpu_affinity(), which ONLY applies 0x555554 when an
-- Intel Xeon E5-2670 v3 (12C/24T) is detected and leaves any other processor's original affinity untouched.
function M.update_cpu_affinity()
    if not (_G.pvn and pvn.cpu_affinity) then return end
    local want = M.cfg.opt_cpu_affinity == true
    if M.cpu_aff_want == want then return end
    M.cpu_aff_want = want
    local applied, eligible, brand, cores, threads, cur_mask, orig_mask = pvn.cpu_affinity(want)
    M.cpu_aff_info = {
        applied = applied, eligible = eligible, brand = brand,
        cores = cores, threads = threads, cur_mask = cur_mask, orig_mask = orig_mask,
    }
end
function M.restore_cpu_affinity()
    M.cpu_aff_want = nil
    if _G.pvn and pvn.cpu_affinity then pcall(pvn.cpu_affinity, false) end
end

function M.update()

    local now = os.clock()
    if M.cpu_aff_want ~= (M.cfg.opt_cpu_affinity == true) then
        local okca, eca = pcall(M.update_cpu_affinity)
        if not okca then M.cpu_aff_err = tostring(eca) end
    end
    local okt, et = pcall(M.title_room, now)
    if not okt then M.room_err = tostring(et) end
    local okld, eld = pcall(M.update_load_screen, now)
    if not okld then M.load_err = tostring(eld) end
    if now - (M.t_black or 0) >= 0.25 then
        M.t_black = now
        local okb, eb = pcall(M.watch_black, now)
        if not okb then M.black_err = tostring(eb) end
    end
    local okr, er = pcall(M.apply_res)
    if not okr then M.res_err = tostring(er) end
    local okh, eh = pcall(M.hide_blur, now)
    if not okh then M.blur_err = tostring(eh) end
    local oku, eu = pcall(M.watch_upscaler, now)
    if not oku then M.up_err = tostring(eu) end
    local okv, ev = pcall(M.update_visit)
    if not okv then M.visit_err = tostring(ev) end
    local okn, en = pcall(M.update_enemies, now)
    if not okn then M.enemy_err = tostring(en) end
    local okd, ed = pcall(M.finger_dot)
    if not okd then M.dot, M.dot_err = nil, tostring(ed) end
    if now - (M.t_lasers or 0) >= 0.5 then
        M.t_lasers = now
        local okl, el = pcall(M.update_lasers, now)
        if not okl then M.laser_err = tostring(el) end
    end
    if now - (M.t_ui2120 or 0) >= 0.5 or M.ui2120_state ~= (M.cfg.hide_ui2120 == true) then
        M.t_ui2120 = now
        local oku2, eu2 = pcall(M.update_ui2120, now)
        if not oku2 then M.ui2120_err = tostring(eu2) end
    end
    local okfd, efd = pcall(M.update_fades, now)
    if not okfd then M.fades_err = tostring(efd) end
    local oksh, esh = pcall(M.update_far_shadows, now)
    if not oksh then M.far_sh_err = tostring(esh) end
    local okdfx, edfx = pcall(M.update_dead_fx, now)
    if not okdfx then M.dead_fx_err = tostring(edfx) end
    local okvo, evo = pcall(M.update_vol_occl, now)
    if not okvo then M.vol_occl_err = tostring(evo) end
    if now - (M.t_falls or 0) >= 0.5 then
        M.t_falls = now
        local okf, ef = pcall(M.update_falls, now)
        if not okf then M.fall_err = tostring(ef) end
    end
    if now - (M.t_health or 0) >= 0.25 then
        M.t_health = now
        local ok, e = pcall(M.update_health, now)
        if not ok then M.god_err = tostring(e) end
    end
    local dt = math.min(now - M.last_time, 0.1)
    M.last_time = now
    if not M.cfg.enabled or M.compare then return deactivate("off") end
    if not vrmod or not vrmod:is_hmd_active() then return deactivate("headset off") end
    local cam = sdk.get_primary_camera()
    local tr = player_transform()
    if not cam or not tr then M.fallen = nil return deactivate("no player") end
    local ctr = cam:call("get_GameObject"):call("get_Transform")
    if M.hold_view(tr, ctr) then return end
    -- Only take over while the game shows its own player camera, never a cutscene or fixed one.
    local cs = sdk.get_managed_singleton("app.CameraSystem")
    local blender = cs and cs:call("getCameraBlender", 0)
    local busy = blender and blender:get_field("_BusyCameraController")
    local kind = busy and busy:get_type_definition():get_full_name() or "none"
    if kind ~= "app.PlayerCameraController" then
        deactivate("camera: " .. kind)
        if M.cfg.flat_cam and kind ~= "none" and kind ~= "app.TitleCameraController" then
            local okc, ec = pcall(M.level_view, tr, ctr, kind)
            if not okc then M.flat_err = tostring(ec) end
        end
        return
    end

    local body = child_named(tr, "Body")
    local head = body and body:call("getJointByName", "Head")
    if not head then return deactivate("no head joint") end

    local view_done = false
    local f = M.cpp("view")
    if f then
        local ok, done = pcall(f, tr:get_address(), ctr:get_address(), body:get_address(), head:get_address(), dt, now, M)
        if ok then view_done = done else M.native_err = tostring(done) end
    end
    if not view_done then
    -- Head offset in the character frame, smoothed so walking animation does not shake the view.
    local root, hp = tr:call("get_Position"), head:call("get_Position")
    local ax, az = tr:call("get_AxisX"), tr:call("get_AxisZ")
    local d = hp - root
    local r = { d.x * ax.x + d.y * ax.y + d.z * ax.z, d.y, d.x * az.x + d.y * az.y + d.z * az.z }
    if M.cfg.stand then
        local okt, et = pcall(M.stand_height, tr, head, root, r[2], now)
        if okt then r[2] = et else M.stand_err = tostring(et) end
    end
    if not M.rel then
        M.rel = r
        M.recenter()
    end
    M.watch_headset(now)
    local a = M.cfg.smooth > 0 and (1 - math.exp(-dt / M.cfg.smooth)) or 1
    for i = 1, 3 do M.rel[i] = M.rel[i] + (r[i] - M.rel[i]) * a end

    local joint = ctr:call("get_Joints"):get_element(0)
    local z = joint:call("get_AxisZ")
    local yaw = math.atan(z.x, z.z)
    local fx, fz = -math.sin(yaw), -math.cos(yaw)
    local pos = joint:call("get_Position")
    -- The body turns with the look, and its head sits ahead of the axis it turns on (26 cm when hunched): an eye tied to
    -- the head goes round in a circle as the head turns. So the eye stays on the axis, and the headset adds the neck's
    -- own movement. Only when the head is far from the axis (leaning, hanging) does the eye go with it.
    local side, front = M.rel[1], M.rel[3]
    if M.cfg.body_axis then
        local far = math.sqrt(side * side + front * front)
        local k = math.max(0, math.min(1, (far - 0.5) / 0.3))
        side, front = side * k, front * k
    end
    pos.x = root.x + ax.x * side + az.x * front + fx * M.cfg.forward
    pos.y = root.y + M.rel[2] + M.cfg.up
    pos.z = root.z + ax.z * side + az.z * front + fz * M.cfg.forward
    -- REFramework adds the whole head movement to this camera: take out (or add) the part the world scale changes.
    -- The frame of the hands (M.pose below) stays without it.
    local base, f = { pos.x, pos.y, pos.z }, M.world_factor()
    if math.abs(f - 1) > 0.001 then
        local h, o, q = vrmod:get_position(0), vrmod:get_standing_origin(), vrmod:get_rotation_offset()
        local v = q * Vector3f.new(h.x - o.x, h.y - o.y, h.z - o.z)
        pos.x = pos.x + (f - 1) * (-fz * v.x - fx * v.z)
        pos.y = pos.y + (f - 1) * v.y
        pos.z = pos.z + (f - 1) * (fx * v.x - fz * v.z)
    end
    joint:call("set_Position", pos)
    if M.cfg.level then
        joint:call("set_Rotation", Quaternion.new(math.cos(yaw / 2), 0, math.sin(yaw / 2), 0))
    end

    -- Levelled view frame used to place the HUD, plus the left hand seen from it.
    local rx, rz = -fz, fx
    M.pose = { x = base[1], y = base[2], z = base[3], fx = fx, fz = fz, rx = rx, rz = rz }
    M.pose_root = root
    local hand = body:call("getJointByName", "L_Hand")
    if hand then
        local h = hand:call("get_Position") - pos
        local t = { h.x * rx + h.z * rz + M.cfg.hack_right, h.y + M.cfg.hack_up, h.x * fx + h.z * fz + M.cfg.hack_fwd }
        t[3] = math.max(0.60, math.min(0.95, t[3]))
        t[2] = math.max(-0.12, math.min(0.25, t[2]))
        local side = M.cfg.hack_right + 0.10            -- the slider moves the limits too
        t[1] = math.max(-0.50 * t[3] + side, math.min(-0.40 * t[3] + side, t[1]))   -- 22 to 27 degrees left
        M.hand = M.hand or t
        local b = 1 - math.exp(-dt / 0.25)
        for i = 1, 3 do M.hand[i] = M.hand[i] + (t[i] - M.hand[i]) * b end
        if not M.wm_off then M.wm_off = M.find_world_matrix(body) end
    end

    end

    local okf, ef = pcall(M.face, tr)
    if not okf then M.face_err = tostring(ef) end
    local oks, es = pcall(M.pick_show)
    if not oks then M.pick_err = tostring(es) end
    local okh, eh = pcall(M.turn_hud, dt)
    if not okh then M.turn_err = tostring(eh) end
    local okg, eg = pcall(M.update_gun, tr)
    if not okg then M.gun_err = tostring(eg) end
    M.update_aim(ctr)
    M.tick = (M.tick or 0) + 1
    if M.cfg.char_scale ~= M.scale_set or M.tick % 30 == 0 then      -- also for characters that appear later
        local oks2, es2 = pcall(M.scale_chars, tr, M.cfg.char_scale)
        if not oks2 then M.scale_err = tostring(es2) end
        M.scale_set = M.cfg.char_scale
    end
    if not M.active or M.tick % 60 == 0 or M.hidden ~= hide_mode() then set_hidden(tr, hide_mode()) end
    local okf, ef = pcall(hand_fade, tr)
    if not okf then M.fade_err = tostring(ef) end
    if M.cfg.hide_partner or M.partner_was and next(M.partner_was) then
        local ok, e = pcall(M.partner, tr, M.cfg.hide_partner)
        if not ok then M.partner_err = tostring(e) end
    end
    M.active, M.reason = true, "first person"
end

-- Small vector and rotation helpers. A rotation is { X, Y, Z }: the three axes in the world.
local function dot(a, b) return a[1] * b[1] + a[2] * b[2] + a[3] * b[3] end
local function cross(a, b) return { a[2] * b[3] - a[3] * b[2], a[3] * b[1] - a[1] * b[3], a[1] * b[2] - a[2] * b[1] } end
local function mad(a, b, k) return { a[1] + b[1] * k, a[2] + b[2] * k, a[3] + b[3] * k } end
local function sub(a, b) return mad(a, b, -1) end
local function len(a) return math.sqrt(dot(a, a)) end
local function unit(a) local l = len(a); return { a[1] / l, a[2] / l, a[3] / l } end
local function arr(v) return { v.x, v.y, v.z } end
local function rot_of(j) return { arr(j:call("get_AxisX")), arr(j:call("get_AxisY")), arr(j:call("get_AxisZ")) } end
local function apply(R, v) return mad(mad(mad({ 0, 0, 0 }, R[1], v[1]), R[2], v[2]), R[3], v[3]) end
local function inv(R, v) return { dot(R[1], v), dot(R[2], v), dot(R[3], v) } end
local function mul(A, B) return { apply(A, B[1]), apply(A, B[2]), apply(A, B[3]) } end
local function quat(R)
    local m00, m10, m20, m01, m11, m21, m02, m12, m22 = R[1][1], R[1][2], R[1][3], R[2][1], R[2][2], R[2][3], R[3][1], R[3][2], R[3][3]
    local t, w, x, y, z = m00 + m11 + m22, 0, 0, 0, 0
    if t > 0 then local k = math.sqrt(t + 1) * 2; w, x, y, z = k / 4, (m21 - m12) / k, (m02 - m20) / k, (m10 - m01) / k
    elseif m00 > m11 and m00 > m22 then local k = math.sqrt(1 + m00 - m11 - m22) * 2; w, x, y, z = (m21 - m12) / k, k / 4, (m01 + m10) / k, (m02 + m20) / k
    elseif m11 > m22 then local k = math.sqrt(1 + m11 - m00 - m22) * 2; w, x, y, z = (m02 - m20) / k, (m01 + m10) / k, k / 4, (m12 + m21) / k
    else local k = math.sqrt(1 + m22 - m00 - m11) * 2; w, x, y, z = (m10 - m01) / k, (m02 + m20) / k, (m12 + m21) / k, k / 4 end
    return Quaternion.new(w, x, y, z)
end
-- Smallest rotation that takes direction a to direction b, applied to R.
local function swing(R, a, b)
    a, b = unit(a), unit(b)
    local k, c = cross(a, b), dot(a, b)
    if c < -0.9999 then return R end
    local function one(v) return mad(mad(mad({ 0, 0, 0 }, v, c), cross(k, v), 1), k, dot(k, v) / (1 + c)) end
    return { one(R[1]), one(R[2]), one(R[3]) }
end

-- Controller in the world (1 = left, 2 = right): position of the grip and rotation of the controller.
-- `held` (right hand only) = name of the weapon in it: the pose then carries the gun's weight and kick.
function M.hand_pose(i, held)
    local sim = i == 2 and M.sim_hand or i == 1 and M.sim_left      -- simulated hands, for tests
    if sim then return sim() end
    local c = vrmod:get_controllers()
    if #c < 2 then return end
    local p = vrmod:get_position(c[i])
    M.still = M.still or {}
    if p.x == 0 and p.y == 0 and p.z == 0 then M.still[i] = nil; return end   -- asleep
    -- A controller left on the table can stay awake. A hand always trembles more than this; after 20 s without
    -- any movement the game's own arm comes back.
    local now, k = os.clock(), M.still[i]
    if not k or math.abs(p.x - k.x) + math.abs(p.y - k.y) + math.abs(p.z - k.z) > 0.002 then
        M.still[i] = { x = p.x, y = p.y, z = p.z, t = now }
    elseif now - k.t > 20 then return end
    local o, m, q = vrmod:get_standing_origin(), vrmod:get_rotation(c[i]), vrmod:get_rotation_offset()
    local P = M.pose
    -- Tracking space to world: x = right, y = up, z = backwards of the levelled camera.
    local function world(x, y, z)
        local v = q * Vector3f.new(x, y, z)
        return { P.rx * v.x - P.fx * v.z, v.y, P.rz * v.x - P.fz * v.z }
    end
    local at, R = { p.x, p.y, p.z }, { { m[0].x, m[0].y, m[0].z }, { m[1].x, m[1].y, m[1].z }, { m[2].x, m[2].y, m[2].z } }
    if held then
        local l = vrmod:get_position(c[1])
        at, R = M.weigh(at, R, held, (l.x ~= 0 or l.y ~= 0 or l.z ~= 0) and { l.x, l.y, l.z } or nil)
    end
    local d, f = world(at[1] - o.x, at[2] - o.y, at[3] - o.z), M.world_factor()
    return { P.x + d[1] * f, P.y + d[2] * f, P.z + d[3] * f }, { world(R[1][1], R[1][2], R[1][3]), world(R[2][1], R[2][2], R[2][3]), world(R[3][1], R[3][2], R[3][3]) }
end

function M.right_hand() return M.hand_pose(2) end

-- The weapon the player is holding: a visible child of the character attached to R_Wep.
local function held_weapon(tr)
    local c = tr:call("get_Child")
    while c do
        if c:call("get_ParentJoint") == "R_Wep" then
            local go = c:call("get_GameObject")
            if go:call("get_DrawSelf") and go:call("get_Name"):match("^wp") then return c, go end
        end
        c = c:call("get_Next")
    end
end

-- Frame of a weapon held in the controller, from the grip pose: -Z runs up the handle and -Y points forward.
-- The barrel lies between the two. Weapon axes: X left, Y up, Z barrel. side = 1 right hand, -1 left hand.
local function grip_frame(gp, gr, side)
    local a = math.rad(M.cfg.gun_pitch)
    local up0, fw0 = mad({ 0, 0, 0 }, gr[3], -1), mad({ 0, 0, 0 }, gr[2], -1)
    local barrel = unit(mad(mad({ 0, 0, 0 }, up0, math.cos(a)), fw0, math.sin(a)))
    local top = unit(mad(mad({ 0, 0, 0 }, up0, math.sin(a)), fw0, -math.cos(a)))
    local W = { cross(top, barrel), top, barrel }
    return W, mad(mad(mad(gp, W[1], -M.cfg.gun_x * side), W[2], M.cfg.gun_y), W[3], M.cfg.gun_z)
end

-- Weight and kick of the weapons, after the user's RE5 VR mod (arm_ik.cpp, gun_weight), written again in Lua.
-- The drawn gun is a body with a mass, held to the controller by a critically damped spring on its place and its turn
-- (starts and stops lag a little, a heavy gun more, nothing swings back). Each shot lifts the muzzle by the weapon's own
-- amount (shots in a row climb), with the arm folding; the shotgun-like ones follow a fixed curve instead. It all runs in
-- the room (tracking space), so walking and turning are not the hand's movement, and is laid on the controller's pose:
-- the drawn gun, the reticle and the bullets go together.
do
    -- mass kg, length m, centre of mass ahead of the grip m; kick degrees, recovery s, sideways share, knock back m, rise rad/s
    local GUNS = {
        wp7900 = { 1.1, 0.27, 0.06, 7, 0.24 }, wp20000 = { 1.1, 0.27, 0.06, 7, 0.24 },           -- Arma de Punho, DS
        wp7000 = { 5.0, 0.7, 0.16, 3, 0.28, 0.35 },                                             -- Carabina de Pulsao
        wp10100 = { 11.0, 1.0, 0.25, proc = true }, wp7700 = { 11.0, 1.0, 0.25, proc = true },     -- Onda, Estilhacador
        wp8000 = { 14.0, 1.0, 0.28, 28, 0.36, 0, 0.035, 70 },                                     -- Britadeira
        wp8100 = { 11.0, 0.95, 0.25, 0.8, 0.20 },                                                  -- Laser
        wp8200 = { 10.0, 0.9, 0.22, 12, 0.30 },                                                   -- Debandador
        wp7600 = { 10.0, 0.8, 0.2, 2.5, 0.24 },                                                  -- Colmeia de Drones
        wp7800 = { 10.0, 0.85, 0.22, 12, 0.30 },                                                   -- Rede de Estase
        wp8300 = { 10.0, 0.85, 0.22, 10, 0.30 },                                                   -- Bombas Pegajosas
        wp8500 = { 10.0, 0.8, 0.2, 8, 0.30 },                                                    -- Distracoes
        wp8600 = { 12.0, 1.0, 0.25, 4, 0.25 },                                                    -- Codigos
        wp8700 = { 10.0, 0.8, 0.2, 10, 0.30 },                                                   -- Barreira
        wp8900 = { 10.0, 0.8, 0.2, 8, 0.30 },                                                    -- Minas
        wp9000 = { 13.0, 1.0, 0.22, 0, 0.30 },                                                    -- Misseis: a launcher does not kick
        wp9100 = { 16.0, 1.2, 0.32, 30, 0.36, 0, 0.035, 70 },                                     -- Canhao de LNA
    }
    local OTHER = { 2.0, 0.5, 0.10, 4, 0.25 }
    -- The shotguns' curve: up in riseS (sharp), back in recoverS (half cosine); at the top, back metres and degrees.
    local PROC = { back = 0.14, pitch = 38, roll = 12, riseS = 0.055, recoverS = 0.40, two = 0.4 }
    -- The wave gun is a big energy blast: more shove back, less flip, a heavier return (same numbers as pv_math.inl).
    local WAVE = { back = 0.21, pitch = 14, roll = 4, riseS = 0.065, recoverS = 0.60, two = 0.65 }
    local STEP, FASTEST, TURN_LEASH, PLACE_LEASH = 0.002, 120, 0.8, 0.15

    local function qmul(a, b)
        return { a[1] * b[1] - a[2] * b[2] - a[3] * b[3] - a[4] * b[4], a[1] * b[2] + a[2] * b[1] + a[3] * b[4] - a[4] * b[3],
            a[1] * b[3] - a[2] * b[4] + a[3] * b[1] + a[4] * b[2], a[1] * b[4] + a[2] * b[3] - a[3] * b[2] + a[4] * b[1] }
    end
    local function conj(q) return { q[1], -q[2], -q[3], -q[4] } end
    local function norm(q)
        local l = math.sqrt(q[1] * q[1] + q[2] * q[2] + q[3] * q[3] + q[4] * q[4])
        return { q[1] / l, q[2] / l, q[3] / l, q[4] / l }
    end
    local function about(axis, angle)
        local s = math.sin(angle * 0.5)
        return { math.cos(angle * 0.5), axis[1] * s, axis[2] * s, axis[3] * s }
    end
    local function rotvec(q)                                    -- axis times angle, the short way round
        local w, x, y, z = q[1], q[2], q[3], q[4]
        if w < 0 then w, x, y, z = -w, -x, -y, -z end
        local s = math.sqrt(x * x + y * y + z * z)
        local k = s > 1e-7 and 2 * math.atan(s, w) / s or 2
        return { x * k, y * k, z * k }
    end
    local function axes(q)                                      -- columns: the body's right, up, back in the room
        local w, x, y, z = q[1], q[2], q[3], q[4]
        return { { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) },
            { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) },
            { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) } }
    end
    local function turn(q, v) return apply(axes(q), v) end

    local function add3(a, b, c) return { a[1] + b[1] + c[1], a[2] + b[2] + c[2], a[3] + b[3] + c[3] } end
    local S = {}
    local function proc_of() return S.name == "wp10100" and WAVE or PROC end
    local function in_hand(p, q)
        S.tx, S.x, S.tq, S.q = p, p, q, q
        S.v, S.w = { 0, 0, 0 }, { 0, 0, 0 }
        S.climb, S.climbV, S.climbGoal, S.yaw, S.yawV, S.yawGoal, S.thump, S.thumpV, S.thumpGoal = 0, 0, 0, 0, 0, 0, 0, 0, 0
        S.proc, S.procN = nil, 0
    end

    function M.weight_drop()
        S.name = nil
        if _G.pvn and pvn.drop then pvn.drop() end
    end

    -- A shot really went off (a new bullet of the gun in the hand).
    function M.kick_shot()
        if M.wave_t and os.clock() - M.wave_t < 0.5 then         -- one kick for each blast of the wave gun
            if M.wave_done == M.wave_t then return end
            M.wave_done = M.wave_t
        end
        if M.cfg.native_hands and _G.pvn and pvn.kick then pvn.kick(M); return end
        local G, k = S.name and (GUNS[S.name] or OTHER), M.cfg.gun_kick
        if not G or k <= 0 then return end
        local two = S.two or 0
        M.kick_n = (M.kick_n or 0) + 1
        if G.proc then
            S.proc = { t = os.clock(), from = S.procN, scale = (1 - (1 - proc_of().two) * two) * k }
            M.two_hands = two
            return
        end
        -- Two hands on the gun: 0.3 of the kick, and a quarter less.
        local hands = (1 - 0.7 * two) * (1 - 0.25 * two) * k
        local rad = math.rad(G[4] * hands)
        S.climbGoal = math.min(S.climbGoal + rad, math.rad(40))
        S.thumpGoal = math.min(S.thumpGoal + (G[7] or 0) * hands, 0.06)
        if (G[6] or 0) > 0 then      -- an automatic climbs and drifts to one side, with a little chance on top
            S.yawGoal = math.max(-0.17, math.min(0.17, S.yawGoal + (-0.45 + 0.55 * (math.random() * 2 - 1)) * G[6] * rad))
        end
    end

    local function spring(p, q, G, dt)
        local weight = M.cfg.gun_weight
        local vt, wt = mad({ 0, 0, 0 }, sub(p, S.tx), 1 / dt), mad({ 0, 0, 0 }, rotvec(qmul(q, conj(S.tq))), 1 / dt)
        if weight <= 0 or len(vt) > 20 then                       -- no weight, or the controller was lost and found
            S.x, S.q, S.v, S.w = p, q, vt, wt
            S.tx, S.tq = p, q
            return
        end
        local grip = 1 + 3 * S.two
        local mass, L, b = G[1], G[2], G[3]
        local m = math.max(mass * weight, 0.05)
        local soft = math.min(1, 4 / mass)                        -- above 4 kg the arm and wrist give: the gun drags
        local k = math.min(4000 * soft * grip, m * FASTEST * FASTEST)
        local c, force, torque = 2 * math.sqrt(k * m), 400 * grip, 100 * grip
        local kA = (400 + 3 * mass * 9.81 * b) * soft * grip
        local across = m * (L * L / 12 + b * b)
        local kAxis, own = { kA, kA, kA * 0.25 }, { across, across, math.max(m * 0.0025, across / 10) }
        local I, D = {}, {}
        for i = 1, 3 do I[i] = math.max(own[i], kAxis[i] / (FASTEST * FASTEST)); D[i] = 2 * math.sqrt(kAxis[i] * I[i]) end
        local n = math.max(1, math.min(30, math.ceil(dt / STEP - 1e-4)))
        local h, dq = dt / n, rotvec(qmul(q, conj(S.tq)))
        for step = 1, n do
            local a = step / n
            local target = mad(S.tx, sub(p, S.tx), a)
            local angle = len(dq) * a
            local want = angle > 1e-7 and norm(qmul(about(unit(dq), angle), S.tq)) or S.tq
            -- the grip
            local f = mad(mad({ 0, 0, 0 }, sub(target, S.x), k), sub(vt, S.v), c)
            if len(f) > force then f = mad({ 0, 0, 0 }, f, force / len(f)) end
            local off0, accel = sub(target, S.x), mad({ 0, 0, 0 }, f, 1 / m)
            S.v = mad(S.v, accel, h)
            S.x = mad(S.x, S.v, h)
            if dot(off0, sub(target, S.x)) < 0 then S.x, S.v = target, vt end     -- no return past the hand
            local off = sub(target, S.x)
            if len(off) > PLACE_LEASH then S.x = mad(target, unit(off), -PLACE_LEASH) end
            -- its turn, about its own axes
            local e = rotvec(qmul(want, conj(S.q)))
            local apart = len(e)
            if apart > TURN_LEASH then
                S.q = norm(qmul(about(unit(e), apart - TURN_LEASH), S.q))
                e = mad({ 0, 0, 0 }, e, TURN_LEASH / apart)
            end
            local o = axes(S.q)
            local eL, dL = inv(o, e), inv(o, sub(wt, S.w))
            local pull, damp = {}, {}
            for i = 1, 3 do pull[i], damp[i] = kAxis[i] * eL[i], D[i] * dL[i] end
            for _, part in ipairs({ pull, damp }) do
                part[3] = math.max(-torque * 0.25, math.min(torque * 0.25, part[3]))
                local pl = len(part)
                if pl > torque then for i = 1, 3 do part[i] = part[i] * torque / pl end end
            end
            -- the centre of mass, ahead of the grip along the barrel, trails the grip's acceleration
            local tau = add3(pull, damp, inv(o, cross(mad({ 0, 0, 0 }, o[3], -b), mad({ 0, 0, 0 }, accel, -m))))
            S.w = mad(S.w, apply(o, { tau[1] / I[1], tau[2] / I[2], tau[3] / I[3] }), h)
            local d = qmul({ 0, S.w[1], S.w[2], S.w[3] }, S.q)
            S.q = norm({ S.q[1] + d[1] * 0.5 * h, S.q[2] + d[2] * 0.5 * h, S.q[3] + d[3] * 0.5 * h, S.q[4] + d[4] * 0.5 * h })
            if dot(e, rotvec(qmul(want, conj(S.q)))) < 0 then S.q, S.w = want, wt end
        end
        S.tx, S.tq = p, q
    end

    local function kick_step(G, dt)
        local recover = G[5] or 0.3
        S.climbGoal = S.climbGoal * math.exp(-dt / recover)
        S.yawGoal = S.yawGoal * math.exp(-dt / recover)
        S.thumpGoal = S.thumpGoal * math.exp(-dt / 0.12)
        local up = G[8] or 55                                     -- up is the gun's force (quick), down is the hand's (soft)
        local n = math.max(1, math.ceil(dt / 0.004))
        local h = dt / n
        local function go(x, v, goal, w) v = v + (w * w * (goal - x) - 2 * w * v) * h; return x + v * h, v end
        for _ = 1, n do
            S.climb, S.climbV = go(S.climb, S.climbV, S.climbGoal, S.climbGoal >= S.climb and up or 14)
            S.yaw, S.yawV = go(S.yaw, S.yawV, S.yawGoal, math.abs(S.yawGoal) >= math.abs(S.yaw) and up or 14)
            S.thump, S.thumpV = go(S.thump, S.thumpV, S.thumpGoal, S.thumpGoal >= S.thump and up * 1.8 or 30)
        end
        local P = S.proc
        if P then
            local t, C = os.clock() - P.t, proc_of()
            if t < C.riseS then
                local u = 1 - t / C.riseS
                S.procN = P.from + (1 - P.from) * (1 - u * u)
            else
                local u = (t - C.riseS) / C.recoverS
                S.procN = u >= 1 and 0 or 0.5 * (1 + math.cos(math.pi * u))
                if u >= 1 then S.proc = nil end
            end
        end
    end

    -- The raw pose of the right controller (position, its three axes, tracking space) in; the pose of the weighted and
    -- kicked gun out. `other` = the left controller's position: near the barrel, it is a second hand on the gun.
    function M.weigh(p, R, name, other)
        if M.cfg.gun_weight <= 0 and M.cfg.gun_kick <= 0 then S.name = nil; return p, R end
        local frame = sdk.call_native_func(sdk.get_native_singleton("via.Application"), sdk.find_type_definition("via.Application"), "get_FrameCount")
        local G = GUNS[name] or OTHER
        local W, at = grip_frame(p, R, 1)
        if frame ~= S.frame or S.name ~= name then
            local qq = quat({ mad({ 0, 0, 0 }, W[1], -1), W[2], mad({ 0, 0, 0 }, W[3], -1) })
            local q, now = norm({ qq.w, qq.x, qq.y, qq.z }), os.clock()
            if S.name ~= name or not S.t or now - S.t > 0.2 then in_hand(at, q); S.name, S.two = name, 0 end
            local dt = math.max(0.001, math.min(0.05, now - (S.t or now)))
            S.t, S.frame = now, frame
            if S.q[1] * q[1] + S.q[2] * q[2] + S.q[3] * q[3] + S.q[4] * q[4] < 0 then q = { -q[1], -q[2], -q[3], -q[4] } end
            local two = 0
            if other then
                local d = sub(other, at)
                local along = math.max(0, math.min(0.35, dot(d, W[3])))
                if len(mad(d, W[3], -along)) < 0.14 then two = 1 end
            end
            S.two = S.two + (two - S.two) * (1 - math.exp(-dt / 0.12))
            spring(at, q, G, dt)
            kick_step(G, dt)

            local drawn = S.q
            local o = axes(S.q)                                   -- the gun's own right, up, back
            local back, lift = { 0, 0, 0 }, { 0, 0, 0 }
            drawn = norm(qmul(about(o[2], S.yaw), drawn))
            if math.abs(S.climb) > 1e-5 then
                drawn = norm(qmul(about(o[1], S.climb), drawn))   -- muzzle up
                -- The arm folds: the forearm turns about the elbow (32 cm from the grip) for most of the climb.
                local arm = S.climb * 0.65
                lift = mad({ 0, 0, 0 }, o[2], 0.32 * math.sin(arm))
                back = mad({ 0, 0, 0 }, o[3], 0.32 * (1 - math.cos(arm)) + 0.0025 * math.deg(S.climb))
            end
            if S.proc and S.procN > 1e-4 then
                local k, C = S.procN * S.proc.scale, proc_of()
                drawn = norm(qmul(about(o[3], -math.rad(C.roll) * k), qmul(about(o[1], math.rad(C.pitch) * k), drawn)))
                back = mad(back, o[3], C.back * k)
            end
            back = mad(back, o[3], S.thump)
            S.offTurn = norm(qmul(drawn, conj(q)))
            S.offMove = add3(sub(S.x, at), lift, back)
            S.lag = math.deg(len(rotvec(S.offTurn)))
            M.weigh_state = S
        end
        local moved = add3(at, S.offMove, turn(S.offTurn, sub(p, at)))
        return moved, { turn(S.offTurn, R[1]), turn(S.offTurn, R[2]), turn(S.offTurn, R[3]) }
    end
end

-- Where the pointing index of the right hand ends, in the grip's frame (measured on the posed hand).
function M.fingertip()
    if M.cfg.native_pad and _G.pvn and pvn.fingertip then return pvn.fingertip(M) end
    local gp, gr = M.hand_pose(2)
    if not gp or not gr then return gp end
    local W = grip_frame(gp, gr, 1)
    local f = M.world_factor() * M.char_factor()          -- the size the hand is drawn at
    return mad(mad(mad(gp, W[1], -0.034 * f), W[2], 0.049 * f), W[3], 0.128 * f)
end

-- Two bone arm: puts the hand joint at T with rotation hr. The joints must be those of the character root:
-- "Body" copies them, so changes made there are lost.
local function bend_arm(tr, s, T, hr)
    local function J(n) return tr:call("getJointByName", s .. n) end
    local up, fo, ha = J("_UpperArm"), J("_Forearm"), J("_Hand")
    if not (up and fo and ha) then return end
    local S, E, H = arr(up:call("get_Position")), arr(fo:call("get_Position")), arr(ha:call("get_Position"))
    local Ru, Rf = rot_of(up), rot_of(fo)
    local la, lb = len(sub(E, S)), len(sub(H, E))
    if M.hidden == "body" then
        -- Floating hands: the glove is an open tube up the forearm, and one saw inside it. The forearm bone is shrunk to
        -- almost nothing just behind the wrist, which draws the glove's mouth together and closes the hand there.
        -- The bone runs along the hand's X (+X right, -X left).
        local k = math.max(0.02, M.cfg.wrist_close)
        local e = mad(T, hr[1], s == "R" and M.cfg.wrist_back or -M.cfg.wrist_back)
        fo:call("set_Position", Vector3f.new(e[1], e[2], e[3]))
        fo:call("set_Rotation", quat(hr))
        local f = M.world_factor()
        fo:call("set_LocalScale", Vector3f.new(k * f, k * f, k * f))
        ha:call("set_LocalScale", Vector3f.new(1 / k, 1 / k, 1 / k))     -- the hand's size is the world factor
        M.closed = M.closed or {}
        M.closed[s] = true
        ha:call("set_Position", Vector3f.new(T[1], T[2], T[3]))
        ha:call("set_Rotation", quat(hr))
        return
    end
    fo:call("set_LocalScale", Vector3f.new(1, 1, 1))
    ha:call("set_LocalScale", Vector3f.new(1, 1, 1))
    local st = sub(T, S)
    local d = math.max(0.05, math.min(len(st), la + lb - 0.002))
    local n = unit(st)
    -- Elbow: down and away from the body.
    local P, k = M.pose, s == "R" and 0.5 or -0.5
    local pole = { P.rx * k, -1, P.rz * k }
    pole = mad(pole, n, -dot(pole, n))
    pole = len(pole) > 0.01 and unit(pole) or { P.rx * k * 2, 0, P.rz * k * 2 }
    local x = (d * d + la * la - lb * lb) / (2 * d)
    local y = math.sqrt(math.max(0, la * la - x * x))
    local E2 = mad(mad(S, n, x), pole, y)
    up:call("set_Rotation", quat(swing(Ru, sub(E, S), sub(E2, S))))
    fo:call("set_Position", Vector3f.new(E2[1], E2[2], E2[3]))
    fo:call("set_Rotation", quat(swing(Rf, sub(H, E), sub(T, E2))))
    ha:call("set_Position", Vector3f.new(T[1], T[2], T[3]))
    ha:call("set_Rotation", quat(hr))
end

-- Both arms follow the controllers all the time, aiming or not. With a weapon in the right hand, the weapon sits
-- in the real hand and points where it points.
function M.update_gun(tr)
    if M.cfg.native_hands and _G.pvn and pvn.gun then         -- all of it in C++ (plugin/pv_body.inl)
        local ok, done = pcall(pvn.gun, tr:get_address(), M)
        if not ok then M.native_err = tostring(done) elseif done then M.hands_n = (M.hands_n or 0) + 1; return end
    end
    local held = nil
    local ha, we = tr:call("getJointByName", "R_Hand"), tr:call("getJointByName", "R_Wep")
    if not (ha and we) then M.gun = nil; return end
    local wt, wgo = held_weapon(tr)
    local now_held = wgo and wgo:call("get_Name")
    if now_held ~= M.held_name then M.held_name, M.hidden = now_held, nil end     -- weapon changed: hide the stowed one now
    -- Hand relative to the weapon, as animated, so the fingers stay on the handle. Kept for empty hands,
    -- and mirrored for the left hand.
    if wt or not M.hold then
        local Rw, Rh = rot_of(we), rot_of(ha)
        M.hold = { p = inv(Rw, sub(arr(ha:call("get_Position")), arr(we:call("get_Position")))), r = { inv(Rw, Rh[1]), inv(Rw, Rh[2]), inv(Rw, Rh[3]) } }
    end
    -- The weapon may be the same object that was hidden while carried on the body.
    if wt and M.hidden == "body" then
        local m = mesh_of(wt)
        if m and not m:call("get_DrawDefault") then m:call("set_DrawDefault", true) end
    end
    local hp, hr = M.hold.p, M.hold.r
    local gp, gr
    if M.cfg.gun_hand then gp, gr = M.hand_pose(2, wt and now_held) end
    if not (wt and gp) then M.weight_drop() end
    M.gun_why = not M.cfg.gun_hand and "off" or not gp and "controller asleep" or not wt and "empty hand" or "ok"
    if gp then
        local W, wpos = grip_frame(gp, gr, 1)
        bend_arm(tr, "R", mad(apply(W, hp), wpos, 1), mul(W, hr))
        if wt then held = { pos = wpos, W = W, t = wt, go = wgo, name = wgo:call("get_Name") } end
    end
    M.gun = held
    if M.gun_why == "off" or M.gun_why == "controller asleep" then M.open_wrist(tr, "R") end
    gp = nil
    if M.cfg.left_hand then gp, gr = M.hand_pose(1) end
    M.left_why = not M.cfg.left_hand and "off" or not gp and "controller asleep" or "ok"
    if not gp then M.open_wrist(tr, "L") end
    if gp then
        -- Mirror across the X of the weapon frame. The left hand bone is the mirror of the right one with its X reversed.
        local W, wpos = grip_frame(gp, gr, -1)
        local function mir(v, k) return { -v[1] * k, v[2] * k, v[3] * k } end
        bend_arm(tr, "L", mad(apply(W, mir(hp, 1)), wpos, 1), mul(W, { mir(hr[1], -1), mir(hr[2], 1), mir(hr[3], 1) }))
    end
end

-- The game turns the character to where it runs (360 degrees, same speed every way). For the picture only, turn it
-- to where the player looks, and give the game its own rotation back at the start of the next frame: movement,
-- speed and animation logic never see the change.
-- ================= CORPO SEMPRE DE FRENTE (nome dado pelo usuario) =================
-- O corpo do Hugh fica sempre de frente para onde o jogador olha, ande para onde andar: a cabeca dele e a do jogador.
-- Menu: "Personagem de frente para o olhar" (cfg.face_view). Em C++: l_face, plugin/pv_view.inl.
-- M.face vira o corpo so para desenhar; M.unface devolve a rotacao do jogo. NAO mexer sem combinar com o usuario.
function M.face(tr)
    if M.cpp_call("face", tr:get_address(), M) then return end
    if not M.cfg.face_view or not M.pose or not vrmod then return end
    local q, m = vrmod:get_rotation_offset(), vrmod:get_rotation(0)
    local b = q * Vector3f.new(m[2].x, m[2].y, m[2].z)      -- headset "backwards", tracking space
    local P = M.pose
    local x, z = -(P.rx * b.x - P.fx * b.z), -(P.rz * b.x - P.fz * b.z)
    if x * x + z * z < 0.04 then return end                 -- looking straight up or down: keep the last turn
    local y = math.atan(x, z)
    if not M.game_rot then M.game_rot = { tr = tr, q = tr:call("get_Rotation") } end
    tr:call("set_Rotation", Quaternion.new(math.cos(y / 2), 0, math.sin(y / 2), 0))
    M.faced = math.deg(y)
end

-- The stick walks to where the player looks, not to where the game's camera points. Only while the game's camera is
-- running, so menus keep their plain directions.
function M.walk_look(lx, ly)
    local f = M.cpp("walk")
    if f then
        local ok, x, y = pcall(f, lx, ly, M)
        if ok then return x, y end
        M.native_err = tostring(x)
    end
    if not M.cfg.walk_look or not M.active or not M.pose or lx * lx + ly * ly < 0.02 then return lx, ly end
    local b = sdk.get_managed_singleton("app.CameraSystem"):call("getCameraBlender", 0):get_field("_BusyCameraController")
    local n = b and b:get_field("_LastUpdateInputAndCameraObjectRotationFrameCount")
    local f = sdk.call_native_func(sdk.get_native_singleton("via.Application"), sdk.find_type_definition("via.Application"), "get_FrameCount")
    M.cam_lag = n and f - n
    if not n or f - n > 5 then return lx, ly end            -- a menu is open
    local q, m = vrmod:get_rotation_offset(), vrmod:get_rotation(0)
    local v = q * Vector3f.new(m[2].x, m[2].y, m[2].z)      -- headset "backwards", tracking space
    local x, z = -v.x, v.z                                  -- look: right and forward of the game's camera
    local l = math.sqrt(x * x + z * z)
    if l < 0.2 then return lx, ly end
    x, z = x / l, z / l
    M.walk_deg = math.deg(math.atan(x, z))
    return lx * z + ly * x, ly * z - lx * x
end

-- The game passes the stick through dampers (0.4 s): turning round, the value crosses zero on the way, so Hugh stops
-- and starts again, and every start and stop slides. In first person the value follows the stick at once.
local DAMPERS = { "MoveDamperHandle", "MoveLoopDamperHandle", "LStickDamperHandle", "MoveIntensityDamperHandle" }
function M.linear_move(driver)                              -- app.PlayerMoveDriver, after its dampers ran
    if not (M.cfg.linear_move and M.cfg.enabled and M.active) then return end
    local f = M.cpp("linear")
    if f then
        local ok, done = pcall(f, driver:get_address(), M)
        if ok and done then return end
    end
    for _, n in ipairs(DAMPERS) do
        local handle = driver:get_field("<" .. n .. ">k__BackingField")
        local damper = handle and handle:get_field("<Damper>k__BackingField")
        if damper then damper:set_field("<Current>k__BackingField", damper:get_field("<Target>k__BackingField")) end
    end
    M.linear_n = (M.linear_n or 0) + 1
end

function M.unface()
    if _G.pvn and pvn.unface then pvn.unface() end
    local g = M.game_rot
    if not g then return end
    M.game_rot = nil
    g.tr:call("set_Rotation", g.q)
end

-- The LEFT hand's gestures, from the user's RE5 VR mod (finger_anim.h, after Oculus' CustomHands). With nothing
-- pressed the game's own animation is left alone; pressing takes the fingers from it: grip = fist; grip with the index
-- off the trigger = pointing; grip and trigger with the thumb off every control = thumbs up; trigger = the index pulls.
do
    -- Degrees per joint, from the straight finger: closed, pointing.
    local FIST = { Index = { 54, 82, 77 }, Middle = { 75, 86, 86 }, Ring = { 78, 92, 85 }, Pinky = { 88, 93, 72 } }
    local POINTED = { 4, 2, 2 }
    local ROLL = { Index = 0.098, Middle = -0.03, Ring = -0.16, Pinky = -0.34 } -- each finger's own turn, radians
    -- The left thumb, as the character's own rotations (x y z w): resting, around a grip, straight, standing up.
    local THUMB = {
        fist = { { 0.002, -0.012, -0.001, 1 }, { 0.068, -0.066, -0.161, 0.982 }, { 0.032, 0.40, -0.038, 0.915 } },
        straight = { { -0.046, 0.002, 0.041, 0.998 }, { 0, 0, -0.04, 0.999 }, { 0, 0, 0, 1 } },
        up = { { -0.09, -0.10, 0.20, 0.971 }, { 0, -0.10, 0.06, 0.993 }, { 0, -0.08, 0, 0.997 } },
    }
    local S = { grip = 0, trigger = 0, point = 0, thumb = 0, joinha = 0 }

    local function clamp(v) return math.max(0, math.min(1, v)) end
    local function lerp(a, b, t) return a + (b - a) * t end
    local function mix(a, b, t)
        local d = a[1] * b[1] + a[2] * b[2] + a[3] * b[3] + a[4] * b[4]
        local q, n = {}, 0
        for i = 1, 4 do q[i] = lerp(a[i], d < 0 and -b[i] or b[i], t); n = n + q[i] * q[i] end
        n = math.sqrt(n)
        for i = 1, 4 do q[i] = q[i] / n end
        return q
    end

    -- grip and trigger 0..1, and whether the index and the thumb rest on their controls.
    function M.finger_inputs()
        if M.sim_fingers then return M.sim_fingers end
        if M.sim then return { grip = M.sim.mod and 1 or 0, trigger = M.sim.RB and 1 or 0, indexTouch = M.sim.RB, thumbTouch = false } end
        local ls = vrmod:get_left_joystick()
        local function on(act) return vrmod:is_action_active(act, ls) end
        local function value(act, click)
            local v = 0
            local ok, got = pcall(function() return vrmod:get_action_value(act(), ls) end)
            if ok and got then v = got end
            return math.max(v, on(click) and 1 or 0)
        end
        local grip = value(function() return vrmod:get_action_grip_value() end, vrmod:get_action_grip())
        local trigger = value(function() return vrmod:get_action_trigger_value() end, vrmod:get_action_trigger())
        local ok, index, thumb = pcall(function()
            return on(vrmod:get_action_trigger_touch()), on(vrmod:get_action_thumb_touch())
        end)
        if not ok then                                        -- an older REFramework: only the presses are known
            local stick = vrmod:get_left_stick_axis()
            index = trigger > 0.05
            thumb = on(vrmod:get_action_a_button()) or on(vrmod:get_action_b_button()) or on(vrmod:get_action_joystick_click())
                or math.abs(stick.x) > 0.2 or math.abs(stick.y) > 0.2
        end
        return { grip = grip, trigger = trigger, indexTouch = index, thumbTouch = thumb }
    end

    -- The bend of one finger joint as a rotation of the left hand.
    local function bend(finger, n, angles)
        local half = -math.rad(angles[n]) / 2                -- negative closes the left hand
        local q = { 0, 0, math.sin(half), math.cos(half) }
        if n > 1 then return q end
        local r = ROLL[finger] / 2
        local x, w = math.sin(r), math.cos(r)                -- roll about the finger, then the bend
        return { x * q[4], -x * q[3], w * q[3], w * q[4] }
    end

    function M.hand_anim(tr)
        local now = os.clock()
        local dt = math.max(0, math.min(0.1, now - (S.t or now)))
        S.t = now
        local i = M.finger_inputs()
        local function rate(v, down) return clamp(v + dt * (down and 20 or -20)) end
        local k = 1 - math.exp(-dt / 0.05)
        S.grip = lerp(S.grip, i.grip > 0.05 and clamp(i.grip) or 0, k)
        S.trigger = lerp(S.trigger, i.trigger > 0.05 and clamp(i.trigger) or 0, k)
        local thumbs = i.grip > 0.7 and i.trigger > 0.7 and not i.thumbTouch
        local pointing = i.grip > 0.7 and not i.indexTouch
        S.point = rate(S.point, not i.indexTouch)
        S.thumb = rate(S.thumb, not i.thumbTouch and not pointing)
        S.joinha = rate(S.joinha, thumbs)
        local grip, trigger = S.grip, S.trigger
        if grip < 0.01 and trigger < 0.01 then return end    -- nothing pressed: the game's animation
        -- Every layer starts from what the game's animation has just set, so the hand leaves it and comes back to it.
        local function apply(name, layers)
            local j = tr:call("getJointByName", "L_" .. name)
            if not j then return end
            local g = j:call("get_LocalRotation")
            local q = { g.x, g.y, g.z, g.w }
            for _, l in ipairs(layers) do
                if l[2] > 0.001 then q = mix(q, l[1], l[2]) end
            end
            j:call("set_LocalRotation", Quaternion.new(q[4], q[1], q[2], q[3]))
        end
        for finger, fist in pairs(FIST) do
            for n = 1, 3 do
                local closed = bend(finger, n, fist)
                local layers = { { closed, grip } }
                if finger == "Index" then
                    layers[2] = { closed, trigger * (1 - S.point * grip) }
                    layers[3] = { bend(finger, n, POINTED), S.point * grip }
                end
                apply(finger .. "F" .. n, layers)
            end
        end
        for n = 1, 3 do
            apply("Thumb" .. n, { { THUMB.fist[n], grip }, { THUMB.straight[n], S.thumb * grip }, { THUMB.up[n], S.joinha } })
        end
        M.finger_n = (M.finger_n or 0) + 1
    end
end

-- Same arm change, earlier in the frame: the game computes the sleeve and shoulder helper joints from the arm
-- (UpdateConstraints) before LockScene. Uses the last view pose, moved along with the character.
function M.early_gun()
    if M.gun and M.gun.name == "wp8000" then pcall(M.drill_buzz) end
    if M.buzz then pcall(M.buzz_step) end
    if M.cfg.ammo then pcall(M.top_up) end
    if M.gun then pcall(M.straighten) end
    if M.touch_mode or M.test_stage == "gun" then pcall(M.point_hand) end
    if M.pick_open then pcall(M.point_hand, "R") end        -- the weapon cross is chosen with the right index
    if not M.active or not M.pose then return end
    local tr = player_transform()
    if not tr or not M.pose_root or M.fallen then return end
    local d, keep = tr:call("get_Position") - M.pose_root, M.pose
    M.pose = { x = keep.x + d.x, y = keep.y + d.y, z = keep.z + d.z, fx = keep.fx, fz = keep.fz, rx = keep.rx, rz = keep.rz }
    local okf, ef = pcall(M.face, tr)
    if not okf then M.face_err = tostring(ef) end
    local ok, e = pcall(M.update_gun, tr)
    M.pose = keep
    if not ok then M.gun_err = tostring(e) end
    -- Left hand gestures, except while it is the hacking finger.
    if M.cfg.left_hand and M.left_why ~= "controller asleep" and not (M.touch_mode or M.test_stage == "gun") then
        local okh, eh = pcall(M.hand_anim, tr)
        if not okh then M.hand_err = tostring(eh) end
    end
end

-- The game still aims from its own third person camera. Trace that line and keep the point it hits,
-- so the reticle can be shown exactly there. Layers: 11 = Bullet (scenery), 8 = characters.
local function trace(from, to, best, skip)
    M.cast = M.cast or sdk.find_type_definition("via.physics.System"):get_method("castRay")
    for _, layer in ipairs({ 11, 8 }) do
        local q = sdk.create_instance("via.physics.CastRayQuery")
        q:call("clearOptions"); q:call("enableAllHits"); q:call("enableNearSort")
        local fi = q:call("get_FilterInfo")
        fi:call("set_Group", 0); fi:call("set_MaskBits", 0xFFFFFFFE); fi:call("set_Layer", layer)
        q:call("set_FilterInfo", fi)
        q:call("setRay(via.vec3, via.vec3)", from, to)
        local r = M.cast:call(nil, q)
        local n = r and r:call("get_NumContactPoints") or 0
        for i = 0, n - 1 do
            local d = r:call("getContactPoint(System.UInt32)", i):get_field("Distance")
            if d >= best then break end
            local col = r:call("getContactCollidable(System.UInt32)", i)
            local go = col and col:call("get_GameObject")
            local name = go and go:call("get_Name") or ""
            if not name:match("^ch0[01]000") and not name:match("^wp") and not (skip and name:match(skip)) then best = d; M.aim_on = name break end
        end
    end
    return best
end
M.trace = trace

function M.update_aim(ctr)
    if not M.gun and (M.tick or 0) % 4 ~= 0 then return end
    if M.cpp_call("aim", ctr:get_address(), M) then return end
    if not M.cfg.reticle then M.aim = nil return end
    local o, z = ctr:call("get_Position"), ctr:call("get_AxisZ")
    local p = M.pose
    if M.gun then                                       -- weapon in the real hand: follow the barrel instead
        local m = M.gun_muzzle()
        local b = M.gun.W[3]
        o, z, p = m, { x = -b[1], y = -b[2], z = -b[3] }, m
    end
    -- Start beside the player, not at the camera behind the shoulder.
    local skip = math.max(0, -((p.x - o.x) * z.x + (p.y - o.y) * z.y + (p.z - o.z) * z.z)) + 0.3
    local function at(d) return Vector3f.new(o.x - z.x * d, o.y - z.y * d, o.z - z.z * d) end
    M.aim_on = nil
    local ok, d = pcall(trace, at(skip), at(skip + 100), 100)
    if not ok then M.ray_err = tostring(d); d = 30 end
    local q = at(skip + d)
    M.aim = { x = q.x, y = q.y, z = q.z, hit = M.aim_on }
end

function M.gun_muzzle()
    local g = M.gun
    local w = g.go:call("getComponent(System.Type)", sdk.typeof("app.Weapon"))
    local j = w and w:call("getMuzzleJoint")
    if not j then return Vector3f.new(g.pos[1], g.pos[2], g.pos[3]) end
    -- Not the joint itself: when the bullet leaves, the game has already put the arm back in its own animation (while
    -- hacking, some 65 cm from the real hand). Only the place of the muzzle inside the weapon is taken from it.
    local o = apply(g.W, inv(rot_of(g.t), sub(arr(j:call("get_Position")), arr(g.t:call("get_Position")))))
    return Vector3f.new(g.pos[1] + o[1], g.pos[2] + o[2], g.pos[3] + o[3])
end

-- The game sends the bullet where its own camera looks, usually from the muzzle but sometimes from elsewhere
-- (weapon against an obstacle). Always start at the muzzle and follow the barrel. When one shot makes several
-- bullets, their spread around the first one is kept.
-- StartTransform (+0x30): Position at +0x30, Rotation at +0x40 (x, y, z, w).
function M.on_shell(req)
    if not M.gun or not M.in_shot then return end
    if M.cpp_call("shell", req:get_address(), M) then return end
    local m = M.gun_muzzle()
    local x, y, z, w = req:read_float(0x40), req:read_float(0x44), req:read_float(0x48), req:read_float(0x4C)
    local g = Quaternion.new(w, x, y, z)
    local R = { arr(g * Vector3f.new(1, 0, 0)), arr(g * Vector3f.new(0, 1, 0)), arr(g * Vector3f.new(0, 0, 1)) }
    -- Bullets of one shot are requested together; a gap means a new shot.
    local now = os.clock()
    if not M.shot_t or now - M.shot_t > 0.03 then M.shot_first = nil; M.kick_shot() end
    M.shot_t = now
    M.shot_first = M.shot_first or R
    local F = M.shot_first
    local q = quat(mul(M.gun.W, { inv(F, R[1]), inv(F, R[2]), inv(F, R[3]) }))
    req:write_float(0x30, m.x); req:write_float(0x34, m.y); req:write_float(0x38, m.z)
    req:write_float(0x40, q.x); req:write_float(0x44, q.y); req:write_float(0x48, q.z); req:write_float(0x4C, q.w)
    M.shots = (M.shots or 0) + 1
end

-- The LNA cannon hangs from the hand 5 degrees turned (the game's own attachment), so its barrel pointed beside the
-- mark: the weapon is squared with the hand.
function M.straighten()
    local t = M.gun.go:call("get_Transform")
    local q = t:call("get_LocalRotation")
    if math.abs(q.x) + math.abs(q.y) + math.abs(q.z) > 0.005 then t:call("set_LocalRotation", Quaternion.new(1, 0, 0, 0)) end
end

-- The drill never goes through shot() or startAttack: it vibrates for as long as its saws turn.
function M.drill_buzz()
    local j = M.gun.go:call("get_Transform"):call("getJointByName", "SawA_Angle")
    if not j then return end
    local q, was = j:call("get_LocalRotation"), M.saw_was
    M.saw_was = { q.x, q.y, q.z, q.w }
    if not was or math.abs(q.x - was[1]) + math.abs(q.y - was[2]) + math.abs(q.z - was[3]) + math.abs(q.w - was[4]) < 0.01 then return end
    M.saw_n = (M.saw_n or 0) + 1
    if not (M.buzz and M.buzz.name == "wp8000") then M.buzz_start("wp8000") end
    if M.buzz then M.buzz.t = os.clock() - 0.06 end
end

-- The laser is not a bullet: it is a beam object (app.shell.LaserShell) that the game keeps placing from its own throw
-- aim, above the head and off to the back. Each time it is updated it is put at the muzzle, along the barrel.
function M.on_laser(shell)
    if not M.gun or M.gun.name ~= "wp8100" then return end
    local tr = player_transform()
    local owner = tr and shell:call("get_AttackOwner")          -- get_Owner is the weapon itself
    if not owner or owner ~= tr:call("get_GameObject") then return end
    local m, q = M.gun_muzzle(), quat(M.gun.W)
    shell:call("set_Position", m)
    shell:call("set_Rotation", q)
    local t = shell:call("get_GameObject"):call("get_Transform")
    t:call("set_Position", m)
    t:call("set_Rotation", q)
    M.laser_n = (M.laser_n or 0) + 1
end
if not M.registered_laser then
    local d = sdk.find_type_definition("app.shell.LaserShell")
    for _, n in ipairs({ "onUpdateShell", "upddateLaserEffect" }) do     -- the game spells it so
        local f = d and d:get_method(n)
        if f then
            M.registered_laser = true
            sdk.hook(f, function(a)
                local ok, e = pcall(function() PVR.on_laser(sdk.to_managed_object(a[2])) end)
                if not ok then PVR.laser_err = tostring(e) end
            end, function(r) return r end)
        end
    end
end

-- Hack target. The game picks the target inside a view cone (via.Frustum, 6 planes n.p + d >= 0) that starts at its
-- own camera, then takes the candidate nearest to the middle of the screen. Both are moved to the barrel here.
local function hack_view()
    if not (M.active and M.cfg.hack_aim and M.gun) then return end
    local t = sdk.get_primary_camera():call("get_GameObject"):call("get_Transform")
    local m, b = arr(M.gun_muzzle()), M.gun.W[3]
    local back = { -b[1], -b[2], -b[3] }
    local right = cross({ 0, 1, 0 }, back)
    right = len(right) > 0.05 and unit(right) or mad({ 0, 0, 0 }, M.gun.W[1], -1)
    return { c = arr(t:call("get_Position")), Rc = rot_of(t), m = m, Rg = { right, cross(back, right), back } }
end

function M.hack_frustum(ret)
    if M.cfg.native_hack and _G.pvn and pvn.frustum then pvn.frustum(sdk.to_int64(ret), M); return end
    local v = hack_view()
    if not v then return end
    M.t_vec4 = M.t_vec4 or sdk.find_type_definition("via.vec4")
    local base = sdk.to_int64(ret)
    local u = sdk.to_valuetype(ret, "via.Frustum")
    local out = {}
    for i = 0, 5 do
        local n, d = { u:read_float(i * 16), u:read_float(i * 16 + 4), u:read_float(i * 16 + 8) }, u:read_float(i * 16 + 12)
        -- Plane 4 looks along the camera. If it does not, this is not the cone we know: leave it alone.
        if i == 0 and dot({ u:read_float(64), u:read_float(68), u:read_float(72) }, v.Rc[3]) > -0.999 then M.hack_skip = (M.hack_skip or 0) + 1; return end
        local k = apply(v.Rg, inv(v.Rc, n))
        out[i] = { k[1], k[2], k[3], d + dot(n, v.c) - dot(k, v.m) }
    end
    for i = 0, 5 do
        local q = sdk.to_ptr(base + i * 16)
        for j, name in ipairs({ "x", "y", "z", "w" }) do sdk.set_native_field(q, M.t_vec4, name, out[i][j]) end
    end
    M.hack_turned = (M.hack_turned or 0) + 1
end

function M.hack_point(ret, unit_pos)
    if M.cfg.native_hack and _G.pvn and pvn.hack_point and unit_pos then
        pvn.hack_point(sdk.to_int64(ret), unit_pos.x, unit_pos.y, unit_pos.z, M)
        return
    end
    local v = hack_view()
    if not v or not unit_pos then return end
    M.t_point = M.t_point or sdk.find_type_definition("via.Point")
    local sm = sdk.get_native_singleton("via.SceneManager")
    local view = sdk.call_native_func(sm, sdk.find_type_definition("via.SceneManager"), "get_MainView")
    local size = view:call("get_Size")
    local w, h = size.w or size:get_field("w"), size.h or size:get_field("h")
    local l = inv(v.Rg, sub(arr(unit_pos), v.m))
    local z = math.max(0.01, -l[3])
    local q = sdk.to_ptr(ret)
    sdk.set_native_field(q, M.t_point, "x", w / 2 + h * l[1] / z)
    sdk.set_native_field(q, M.t_point, "y", h / 2 - h * l[2] / z)
end

-- The search (canPuzzle) also demands a target in the front half of the game camera, from CameraStatus._AxisX (+0x30).
-- Lend it the weapon's right axis only while the search runs.
function M.hack_search_begin()
    M.hack_search_end()
    local v = hack_view()
    if not v then return end
    local st = sdk.get_managed_singleton("app.CameraSystem"):get_field("_CameraBlenders"):get_element(0):call("get_CameraStatus")
    M.lent = { st = st, x = st:read_float(0x30), y = st:read_float(0x34), z = st:read_float(0x38) }
    st:write_float(0x30, v.Rg[1][1]); st:write_float(0x34, v.Rg[1][2]); st:write_float(0x38, v.Rg[1][3])
end

function M.hack_search_end()
    local l = M.lent
    if not l then return end
    M.lent = nil
    l.st:write_float(0x30, l.x); l.st:write_float(0x34, l.y); l.st:write_float(0x38, l.z)
end

-- Offset of the world matrix inside via.Transform, found by comparing memory with the getter.
function M.find_world_matrix(t)
    local m = t:call("get_WorldMatrix")
    for off = 0x40, 0x180, 0x10 do
        local ok = true
        for i = 0, 3 do
            local row = m[i]
            for k, v in ipairs({ row.x, row.y, row.z, row.w }) do
                if math.abs(t:read_float(off + i * 16 + (k - 1) * 4) - v) > 0.0005 then ok = false break end
            end
            if not ok then break end
        end
        if ok then return off end
    end
end

-- right/up/fwd: unit axes of the canvas in the world; pos: world position of the canvas centre.
-- The same sums in C++ (plugin/pv_native.cpp): these run for every GUI element of every eye, and in Lua they were the
-- heaviest part of the mod. Without them, or with cfg.native off, they are done here.
local function native() return M.cfg.native and _G.pvn end
local function address(t) if type(t) == "number" then return t end; return t:get_address() end

local function write_matrix(t, right, up, fwd, pos, s)
    local o = M.wm_off
    local N = native()
    if N then
        return N.write(address(t), o, right[1], right[2], right[3], up[1], up[2], up[3], fwd[1], fwd[2], fwd[3],
            pos[1], pos[2], pos[3], s)
    end
    local rows = { { -right[1] * s, -right[2] * s, -right[3] * s, 0 }, { up[1] * s, up[2] * s, up[3] * s, 0 },
        { fwd[1] * s, fwd[2] * s, fwd[3] * s, 0 }, { pos[1], pos[2], pos[3], 1 } }
    for i = 1, 4 do for k = 1, 4 do t:write_float(o + (i - 1) * 16 + (k - 1) * 4, rows[i][k]) end end
end

-- ui3400 and ui21x0 are drawn by the game's own GuiCamera: fixed at the map origin with its own 40 degree lens.
-- Take the wanted world pose to the eye being drawn, then undo the difference between the two lenses, so
-- (GuiCamera lens) x (this matrix) lands exactly where (headset lens) x (world pose) would.
local function write_matrix_gui(t, right, up, fwd, pos, s)
    local N = native()
    if N then
        return N.write_gui(address(t), M.wm_off, right[1], right[2], right[3], up[1], up[2], up[3], fwd[1], fwd[2], fwd[3],
            pos[1], pos[2], pos[3], s)
    end
    local cam = sdk.get_primary_camera()
    local v, h = cam:call("get_ViewMatrix"), cam:call("get_ProjectionMatrix")
    local g = sdk.get_managed_singleton("app.GuiManager"):call("get_GuiCamera"):call("get_ProjectionMatrix")
    local v0, v1, v2, v3, h2 = v[0], v[1], v[2], v[3], h[2]
    local hx, hy, gx, gy = h[0].x, h[1].y, g[0].x, g[1].y
    local function conv(p, w)
        local x = v0.x * p[1] + v1.x * p[2] + v2.x * p[3] + v3.x * w
        local y = v0.y * p[1] + v1.y * p[2] + v2.y * p[3] + v3.y * w
        local z = v0.z * p[1] + v1.z * p[2] + v2.z * p[3] + v3.z * w
        return { (hx * x + h2.x * z) / gx, (hy * y + h2.y * z) / gy, z }
    end
    write_matrix(t, conv(right, 0), conv(up, 0), conv(fwd, 0), conv(pos, 1), s)
end

local function grid_root(go)
    local c = go:call("getComponent(System.Type)", sdk.typeof("app.GuiBehaviorV2")):get_field("<_Control>k__BackingField")
    return c and c:get_field("_LayoutGui"):get_field("_Root")
end

-- ui3510 is the other hacking screen (four buttons and a timer): main > layout > puzzle.
-- Full-screen shade (rect_, rect_1) and effect textures (VFXtex, two coloured squares): hidden, they look
-- like leftovers once the screen is small.
local BACKDROP = { rect_ = true, rect_1 = true, VFXtex = true, bg = true }      -- bg: the shade of ui3500
local function child(k, name)
    k = k and k:call("get_Child")
    while k and k:call("get_Name") ~= name do k = k:call("get_Next") end
    return k
end
local function buttons_root(el)
    local layout, puzzle = child(child(el:call("get_View"), "main"), "layout"), nil
    local k = layout and layout:call("get_Child")
    while k do
        local n = k:call("get_Name")
        if n == "puzzle" then puzzle = k elseif BACKDROP[n] then k:call("set_Visible", false) end
        k = k:call("get_Next")
    end
    return puzzle
end

-- The headset as it is drawn right now, for panels that stay fixed in front of the eyes. Taken from the camera of
-- the eye being drawn, moved back to the middle of the head so that both eyes agree on the distance.
local function head_frame()
    local N = native()
    if N then
        local e = vrmod:get_current_eye_transform(false)[3]
        local r1, r2, r3, u1, u2, u3, f1, f2, f3, c1, c2, c3 = N.head(e.x, e.y, e.z)
        M.head_seen = { r = { r1, r2, r3 }, u = { u1, u2, u3 }, f = { f1, f2, f3 }, c = { c1, c2, c3 } }
        return M.head_seen
    end
    local v = sdk.get_primary_camera():call("get_ViewMatrix")
    local v0, v1, v2, v3 = v[0], v[1], v[2], v[3]
    local r, u, b = { v0.x, v1.x, v2.x }, { v0.y, v1.y, v2.y }, { v0.z, v1.z, v2.z }
    local e = vrmod:get_current_eye_transform(false)[3]
    local x, y, z = v3.x + e.x, v3.y + e.y, v3.z + e.z
    local c = {}
    for i = 1, 3 do c[i] = -(r[i] * x + u[i] * y + b[i] * z) end
    M.head_seen = { r = r, u = u, f = { -b[1], -b[2], -b[3] }, c = c }
    return M.head_seen
end

-- The same frame without the head's tilt: flat things (texts, marks, indicators) still face the eyes, but stay upright
-- in the world instead of rolling with the head. Looking almost straight up or down the sideways axis is kept.
local function level(h)
    local x, z = -h.f[3], h.f[1]
    if x * x + z * z < 0.04 then x, z = h.r[1], h.r[3] end
    local l = math.sqrt(x * x + z * z)
    local r, f = { x / l, 0, z / l }, h.f
    local u = { r[2] * f[3] - r[3] * f[2], r[3] * f[1] - r[1] * f[3], r[1] * f[2] - r[2] * f[1] }
    return { r = r, u = u, f = f, c = h.c }
end

-- Parked hacking screen: opens in the left corner of what the headset sees, turned to the eyes, and stays there until
-- it closes. With the HUD fixed to the view (hud_lock) it follows the headset instead, except while the finger is at
-- work (left grip held), or every head movement would shift the squares; afterwards it glides back.
-- Returns, from the camera p, the offset of the screen and its direction away from the eyes.
function M.hack_corner(p, h, now)
    local side, up, fwd = -0.26 + (M.cfg.hack_right + 0.10), -0.08 + (M.cfg.hack_up - 0.20), 0.50 + (M.cfg.hack_fwd - 0.30)
    local w, e = {}, {}
    for i = 1, 3 do e[i] = h.r[i] * side + h.u[i] * up + h.f[i] * fwd; w[i] = h.c[i] + e[i] end
    w = { w[1] - p.x, w[2] - p.y, w[3] - p.z }
    -- kept in the axes of the game's camera, so that a still screen moves along with the player
    local function into(v) return { v[1] * p.rx + v[3] * p.rz, v[2], v[1] * p.fx + v[3] * p.fz } end
    local function out(v) return { p.rx * v[1] + p.fx * v[3], v[2], p.rz * v[1] + p.fz * v[3] } end
    local goal = { into(w), into(e) }
    local k = M.hack_still
    if k and now - k.seen < 0.3 and (M.touch_mode or not M.cfg.hud_lock) then k.free = nil
    elseif k and now - k.seen < 0.3 and (k.held or k.free and now - k.free < 0.3) then
        k.free = k.free or now
        local b = math.min(1, (now - k.free) / 0.3)
        k = { free = k.free, from = k.from or k.at }
        k.at = {}
        for n = 1, 2 do k.at[n] = {}; for i = 1, 3 do k.at[n][i] = k.from[n][i] + (goal[n][i] - k.from[n][i]) * b end end
    else k = { at = goal } end
    k.held, k.seen = M.touch_mode and true or false, now
    if k.held then k.from = nil end
    M.hack_still = k
    return out(k.at[1]), out(k.at[2])
end

-- Hacking screens: the game puts them 15 m away and 6 m to the right. Bring them next to the left hand.
-- width: size in metres of the playable part at scale 1.
local function place_hack(root, t, width)
    if not root then return end
    M.hack_at = os.clock()
    -- Parked: a fixed spot within reach of the left finger, instead of following the left hand.
    local w, p, h = root:call("get_WorldMatrix"), M.pose, M.hand
    if M.cfg.hack_fixed then
        h = { -0.20 + (M.cfg.hack_right + 0.10), -0.08 + (M.cfg.hack_up - 0.20), 0.50 + (M.cfg.hack_fwd - 0.30) }
    end
    local a, q = w[0], w[3]
    local phi = math.atan(-a.z, a.x)                    -- the game tilts the grid; undo it
    local tx = { p.rx * h[1] + p.fx * h[3], h[2], p.rz * h[1] + p.fz * h[3] }
    local e = tx
    if M.cfg.hack_fixed then tx, e = M.hack_corner(p, head_frame(), os.clock()) end
    local l = math.sqrt(e[1] ^ 2 + e[2] ^ 2 + e[3] ^ 2)
    local n = { e[1] / l, e[2] / l, e[3] / l }          -- from the eyes to the grid
    local hl = math.sqrt(n[1] ^ 2 + n[3] ^ 2)
    local r = { -n[3] / hl, 0, n[1] / hl }
    local u = { r[2] * n[3] - r[3] * n[2], r[3] * n[1] - r[1] * n[3], r[1] * n[2] - r[2] * n[1] }
    local cs, sn = math.cos(phi), math.sin(phi)
    local F, R = {}, {}
    for i = 1, 3 do F[i] = cs * n[i] - sn * r[i]; R[i] = cs * r[i] + sn * n[i] end
    local s = M.cfg.hack_size / width
    local dx, dy, dz = (q.x - 960) * 0.01 * s, -(q.y - 540) * 0.01 * s, q.z * 0.01 * s
    local o = { p.x, p.y, p.z }
    -- For the finger: where the grid's root ended up, and the panel's axes (r right, u up, n away from the eyes).
    M.hk = { c = { p.x + tx[1], p.y + tx[2], p.z + tx[3] }, r = r, u = u, n = n, R = R, F = F, s = s, q = { q.x, q.y, q.z }, t = os.clock() }
    for i = 1, 3 do o[i] = o[i] + tx[i] - (R[i] * dx + u[i] * dy + F[i] * dz) end
    if M.cfg.hand_over then write_matrix(t, R, u, F, o, s) else write_matrix_gui(t, R, u, F, o, s) end
end
-- View +0x1B0 holds the view's switches: 0x200 = drawn by the game's own HUD camera, 0x8 = depth test.
-- With the headset camera instead, the depth test works and the hand covers the panel.
local function hack_camera(el)
    local v = el:call("get_View")
    local bits = v:read_dword(0x1b0)
    local want = M.cfg.hand_over and ((bits & ~0x200) | 0x8) or ((bits | 0x200) & ~0x8)
    if want ~= bits then v:write_dword(0x1b0, want) end
end

-- Status panels (ui2100 to ui2160): same layout, closer to the eyes.
M.depth = {}
-- Screen texts and menus: REFramework hangs them 1 m in front of the game's camera. Hang them on the headset instead.
-- Elements it placed somewhere else (attached to things in the world) are left alone.
-- Button prompts (ui3010 the text, ui2020 the button) hang on the object, often under the feet or to the side.
-- The one with a text is brought to a fixed spot below the centre and made larger.
local PROMPT = { ui3010Gui = "type", ui2020Gui = "scale_type" }
local function prompt_anchor(name, el)
    local c = el:call("get_View"):call("get_Child")
    for _, k in ipairs({ "main", "layout", PROMPT[name] }) do
        while c and c:call("get_Name") ~= k do c = c:call("get_Next") end
        if not c then return end
        if k ~= PROMPT[name] then c = c:call("get_Child") end
    end
    if not c or not c:call("get_ActualVisible") then return end
    local g, now = c:call("get_GlobalPosition"), os.clock()
    if name == "ui3010Gui" then M.prompt = { x = g.x, y = g.y, t = now }; return g end
    local q = M.prompt
    if q and now - q.t < 0.2 and math.abs(q.x - g.x) < 80 and math.abs(q.y - g.y) < 150 then return q end
end
-- Scale that makes a 1920 x 1080 panel at distance d reach the edges of the headset's view.
local function view_scale(d)
    local N = native()
    local xx, yy, cx, cy
    if N then xx, yy, cx, cy = N.lens()
    else
        local m = sdk.get_primary_camera():call("get_ProjectionMatrix")
        xx, yy, cx, cy = m[0].x, m[1].y, m[2].x, m[2].y
    end
    return (1 + math.abs(cx)) / xx * d / 9.6, (1 + math.abs(cy)) / yy * d / 5.4      -- half of it is 960 x 540 units of 0.01
end

local function lock_text(name, t, el)
    local o = M.wm_off
    local h = head_frame()
    local raw = h                                           -- as the headset is, tilt included
    local N = native()
    local px, py, pz, s
    if N then px, py, pz, s = N.read(address(t), o)
    else
        px, py, pz = t:read_float(o + 48), t:read_float(o + 52), t:read_float(o + 56)
        s = math.sqrt(t:read_float(o + 16) ^ 2 + t:read_float(o + 20) ^ 2 + t:read_float(o + 24) ^ 2)
    end
    local x, y, z = px - h.c[1], py - h.c[2], pz - h.c[3]
    if x * x + y * y + z * z > 2.25 or s < 1e-6 then return end
    local d = M.cfg.text_dist
    -- Shelter menus (ui5120, firmware updater): still in the room, beside Hugh, with everything drawn along with them (help line and buttons: ui0400).
    if M.cfg.menu_side and M.flat and os.clock() - M.flat.t < 0.2 then
        local menu = name:match("^ui5%d%d%dGui$")
        if menu then M.side_at = os.clock() end
        if name == "ui5120Gui" then M.fw_at = os.clock() end
        if menu or not name:match("Fade") and M.side_at and os.clock() - M.side_at < 0.2 then
            h = M.flat; d = d * h.far; M.side_n = (M.side_n or 0) + 1
        end
    end
    -- Pause and facility menus (ui5xxx) in first person: hang in the room, upright, where the head was looking when the
    -- menu opened, with everything drawn along with them. Kept for the screens opened from there while not playing.
    if M.active then
        local now, p = os.clock(), M.pause
        if (name:match("^ui5%d%d%dGui$") or (p and now - p.t < 0.3)) and not M.playing() then
            if p and now - p.t <= 0.3 then p.t = now
            else
                local fx, fz = h.f[1], h.f[3]
                local l = math.sqrt(fx * fx + fz * fz)
                if l > 0.2 then
                    fx, fz = fx / l, fz / l
                    M.pause = { r = { -fz, 0, fx }, u = { 0, 1, 0 }, f = { fx, 0, fz }, c = { h.c[1], h.c[2], h.c[3] }, t = now }
                end
            end
        end
        if M.pause and now - M.pause.t < 0.2 and not name:match("Fade") then h = M.pause end
    end
    if name == "ui0210Gui" then
        local now, lf = os.clock(), M.load_frame
        if lf and now - lf.t <= 0.5 then lf.t = now
        else
            local fx, fz = h.f[1], h.f[3]
            local l = math.sqrt(fx * fx + fz * fz)
            if l > 0.2 then
                fx, fz = fx / l, fz / l
                M.load_frame = { r = { -fz, 0, fx }, u = { 0, 1, 0 }, f = { fx, 0, fz }, c = { h.c[1], h.c[2], h.c[3] }, t = now }
            end
        end
        if M.load_frame then h = M.load_frame end
    end
    if h == raw and not name:match("Fade") then h = level(h) end    -- fades keep the tilt, to cover the whole view
    if name:match("Fade") then                              -- fades must cover everything: the headset sees much more height than a screen
        local sx, sy = view_scale(d)
        local r, u, c = {}, {}, {}
        for i = 1, 3 do r[i] = h.r[i] * sx * 1.15; u[i] = h.u[i] * sy * 1.15; c[i] = h.c[i] + h.f[i] * d end
        write_matrix(t, r, u, h.f, c, 1)
        M.fade_n = (M.fade_n or 0) + 1
        return
    end
    s = s * d * M.cfg.text_size
    local x, y = 0, 0
    if PROMPT[name] then
        local ok, g = pcall(prompt_anchor, name, el)
        if not ok then M.prompt_err = tostring(g)
        elseif g then
            s = s / M.cfg.text_size * M.cfg.prompt_size
            x = -0.24 * d - (g.x - 960) * 0.01 * s
            y = -0.34 * d + (g.y - 540) * 0.01 * s
        end
    end
    local c = {}
    for i = 1, 3 do c[i] = h.c[i] + h.f[i] * d + h.r[i] * x + h.u[i] * y end
    write_matrix(t, h.r, h.u, h.f, c, s)
    M.text_n = (M.text_n or 0) + 1
    M.texts = M.texts or {}; M.texts[name] = (M.texts[name] or 0) + 1
    return s
end
-- Enemy bar, damage number, weak point brackets, target mark, attack warning and lock-on. The game keeps their exact point in the world in LocalPosition,
-- but draws them at a pixel worked out for a flat screen, which misses the enemy in the headset. Put that pixel on
-- the point itself, at the point's own depth, with the same apparent size as before.
local MARKERS = { ui3200Gui = true, ui3201Gui = true, ui3202Gui = true, ui3203Gui = true, ui3204Gui = true, ui3205Gui = true,
    ui4001Gui = true }                                   -- balloon over Diana's head ("!", "?", music note)
local function place_marker(name, t, el)
    local w = t:call("get_LocalPosition")
    if w.x == 0 and w.y == 0 and w.z == 0 then return false end
    local h, o = level(head_frame()), M.wm_off
    local d = { w.x - h.c[1], w.y - h.c[2], w.z - h.c[3] }
    local l = math.sqrt(d[1] ^ 2 + d[2] ^ 2 + d[3] ^ 2)
    local s = math.sqrt(t:read_float(o + 16) ^ 2 + t:read_float(o + 20) ^ 2 + t:read_float(o + 24) ^ 2)
    local c = el:call("get_View"):call("get_Child")
    while c and c:call("get_Name") ~= "main" do c = c:call("get_Next") end
    if not c or s < 1e-6 or l < 0.2 or l > 500 then return false end
    s = s * l * M.cfg.text_size
    local q = c:call("get_Position")
    local x, y = (q.x - 960) * 0.01 * s, (540 - q.y) * 0.01 * s
    local at = {}
    for i, v in ipairs({ w.x, w.y, w.z }) do at[i] = v - h.r[i] * x - h.u[i] * y end
    write_matrix(t, h.r, h.u, h.f, at, s)
    M.marker_n = (M.marker_n or 0) + 1
    return true
end

-- Objective and item indicators (ui4000): one panel, one icon per target, each placed by the game in pixels of a flat
-- screen, so none sits on its target in the headset. With the target's own point in the world (WorldPos) the icon is
-- put in its real direction; outside a comfortable field it stays at the edge and its arrow points the way.
local EDGE_X, EDGE_Y = 0.70, 0.53                        -- tangents of 35 and 28 degrees
function M.icons(at)                                       -- for plugin/pv_hack.inl: the dictionary's enumerator stays here
    local out = {}
    local e = sdk.to_managed_object(at):get_field("_MapIconDic"):call("GetEnumerator")
    while e:call("MoveNext") do
        local kv = e:call("get_Current")
        out[#out + 1] = (kv:get_field("value") or kv:get_field("_value")):get_address()
    end
    return out
end
function M.player() local t = player_transform(); return t and t:get_address() or 0 end
function M.objectives(el)
    local go = el:call("get_GameObject")
    local ctl = go:call("getComponent(System.Type)", sdk.typeof("app.GuiBehaviorV2")):get_field("<_Control>k__BackingField")
    local t, o, h = go:call("get_Transform"), M.wm_off, level(head_frame())
    local len = math.sqrt(t:read_float(o + 16) ^ 2 + t:read_float(o + 20) ^ 2 + t:read_float(o + 24) ^ 2)
    if len < 1e-6 then return end
    local icons, d = {}, 20                              -- d: the panel hangs as far as the nearest target in view
    local e = ctl:get_field("_MapIconDic"):call("GetEnumerator")
    while e:call("MoveNext") do
        local kv = e:call("get_Current")
        local icon = kv:get_field("value") or kv:get_field("_value")
        local w = icon:call("get_WorldPos")
        local v = { w.x - h.c[1], w.y - h.c[2], w.z - h.c[3] }
        local x, y, z = 0, 0, 0
        for i = 1, 3 do x, y, z = x + v[i] * h.r[i], y + v[i] * h.u[i], z + v[i] * h.f[i] end
        local inside = z > 0 and (x / z / EDGE_X) ^ 2 + (y / z / EDGE_Y) ^ 2 <= 1
        if inside then
            x, y = x / z, y / z
            d = math.min(d, z)
        else
            if z < 0 then
                y = y * 0.3                               -- behind: say "turn", not "look down"
                if math.abs(x) < 0.1 and math.abs(y) < 0.1 then x = 1 end
            end
            local k = 1 / math.sqrt((x / EDGE_X) ^ 2 + (y / EDGE_Y) ^ 2)
            x, y = x * k, y * k
        end
        icons[#icons + 1] = { icon = icon, x = x, y = y, inside = inside }
    end
    d = math.max(2, d)
    local s = len * d * M.cfg.text_size
    local unit = d / (0.01 * s)                           -- panel pixels for one unit of tangent
    local c = {}
    for i = 1, 3 do c[i] = h.c[i] + h.f[i] * d end
    write_matrix(t, h.r, h.u, h.f, c, s)
    for _, a in ipairs(icons) do
        local px, py = 960 + a.x * unit, 540 - a.y * unit
        a.icon:get_field("PnlParent"):call("set_Position", Vector3f.new(px, py, 0))
        local side, down = a.icon:get_field("PnlArrow01"), a.icon:get_field("PnlArrow00")
        local on, off = a.inside and down or side, a.inside and side or down
        if on:call("get_PlayState") ~= "DEFAULT" then on:call("set_PlayState", "DEFAULT") end
        if off:call("get_PlayState") ~= "DISABLE" then off:call("set_PlayState", "DISABLE") end
        if not a.inside then side:call("set_Rotation", Vector3f.new(0, 0, math.deg(math.atan(py - 540, px - 960)))) end
    end
    M.objective_n = (M.objective_n or 0) + 1
end

-- "System Error" after death (ui0200): the red picture and the blur behind the words reach the edges of the view,
-- the words and buttons keep the size s of the other texts. s = nil puts the flat size back.
local function fill_back(el, s)
    local function find(c, name)
        while c and c:call("get_Name") ~= name do c = c:call("get_Next") end
        return c
    end
    local layout = find(find(el:call("get_View"):call("get_Child"), "main"):call("get_Child"), "layout")
    local blur = find(find(layout:call("get_Child"), "bg"):call("get_Child"), "blur")
    local tex = find(find(layout:call("get_Child"), "message"):call("get_Child"), "tex_bg")
    local w, h = 1920, 1080
    if s then
        local sx, sy = view_scale(M.cfg.text_dist)
        w, h = w * math.max(1, sx / s), h * math.max(1, sy / s)
    end
    -- The picture keeps its proportions, so its circles stay round: enlarged until it covers both ways, the sides are left out.
    local function size(c, cw, ch)
        local z = c:call("get_Size")
        z.w, z.h = cw, ch
        c:call("set_Size", z)
    end
    size(blur, w, h); size(tex, math.max(w, h / 0.5625), math.max(h, w * 0.5625))
    blur:call("set_Position", Vector3f.new(960 - w / 2, 540 - h / 2, 0))      -- hangs from its corner, the picture from its centre
    M.back = s and { w = w, h = h } or nil
end

-- Low life warning (ui2030): red borders made for the edges of a flat screen. Stretched to the edges of the headset's view.
local function fill_view(t)
    local h, d = head_frame(), M.cfg.text_dist
    local sx, sy = view_scale(d)
    local r, u, c = {}, {}, {}
    for i = 1, 3 do r[i] = h.r[i] * sx; u[i] = h.u[i] * sy; c[i] = h.c[i] + h.f[i] * d end
    write_matrix(t, r, u, h.f, c, 1)
    M.fill_n = (M.fill_n or 0) + 1
end

-- The weapon cross (ui2150) at the place where the right hand was when R3 went down, turned to the eyes.
local function place_cross(t)
    local a, P, h = M.pick.a, M.pose, head_frame()
    local at = { P.x + P.rx * a[1] + P.fx * a[3], P.y + a[2], P.z + P.rz * a[1] + P.fz * a[3] }
    local n = { at[1] - h.c[1], at[2] - h.c[2], at[3] - h.c[3] }
    local l = math.sqrt(n[1] ^ 2 + n[2] ^ 2 + n[3] ^ 2)
    n = { n[1] / l, n[2] / l, n[3] / l }
    local hl = math.sqrt(n[1] ^ 2 + n[3] ^ 2)
    if hl < 0.05 then return end
    local r = { -n[3] / hl, 0, n[1] / hl }
    local u = { r[2] * n[3] - r[3] * n[2], r[3] * n[1] - r[1] * n[3], r[1] * n[2] - r[2] * n[1] }
    local s = 0.06 * M.cfg.pick_size
    local x, y, z = (M.cross[1] - 960) * 0.01 * s, -(M.cross[2] - 540) * 0.01 * s, M.cross[3] * 0.01 * s
    local o = {}
    for i = 1, 3 do o[i] = at[i] - (r[i] * x + u[i] * y + n[i] * z) end
    write_matrix_gui(t, r, u, n, o, s)
    M.cross_n = (M.cross_n or 0) + 1
end
M.cross = { 1661, 874, 1484 }       -- middle of the cross on the panel, in the panel's own units
local function place_hud(name, el, t, still)              -- still: frame of the room to hang on (shelter menus)
    if name == "ui2150Gui" and M.pick_open and M.pick and M.pick.a then return place_cross(t) end
    local d = M.depth[name]
    local dist = M.cfg.hud_dist * (still and still.far or 1)
    if not d or d.n % 60 == 0 then
        local z, c = 0, el:call("get_View"):call("get_Child")
        for _, k in ipairs({ "layout", "offset", "over" }) do
            c = c and c:call("get_Child")
            while c and c:call("get_Name") ~= k do c = c:call("get_Next") end
        end
        -- Which side its picture is on (LB, CB, RB...) and the 10 degrees the game already turns it.
        local side, turned = 0, 0
        if c then
            z = c:call("get_GlobalPosition").z * 0.01
            local n = c:call("get_Child")
            while n and n:call("get_Name") ~= "normal" do n = n:call("get_Next") end
            local pic = n and n:call("get_Child")
            local first = pic and pic:call("get_Name"):sub(1, 1)
            side = first == "L" and -1 or first == "R" and 1 or 0
            if side ~= 0 then turned = math.rad(n:call("get_Rotation").y) end
        end
        d = { n = 0, z = z, side = side, turned = turned }; M.depth[name] = d
    end
    d.n = d.n + 1
    local p, s = M.pose, M.cfg.hud_size * dist / 14.84
    local k = dist - d.z * s
    -- Curved: the side pieces go around the head, at the same distance as the middle one and facing the eyes.
    -- r, u, f: axes of the flat HUD; c: the eyes.
    local function curved(r, u, f, c)
        local x = d.side * 6.8 * s                          -- middle of what a side piece shows: 680 units of 0.01
        local a = x / dist
        local ca, sa, cb, sb = math.cos(a), math.sin(a), math.cos(a - d.turned), math.sin(a - d.turned)
        local r2, f2, o = {}, {}, {}
        for i = 1, 3 do
            r2[i], f2[i] = r[i] * cb - f[i] * sb, f[i] * cb + r[i] * sb
            o[i] = c[i] + (f[i] * ca + r[i] * sa) * dist - r2[i] * x - f2[i] * d.z * s
        end
        write_matrix_gui(t, r2, u, f2, o, s)
    end
    local bend = M.cfg.hud_curve and d.side ~= 0
    if M.cfg.hud_lock or still then
        local h = still or head_frame()
        if still and d.side < 0 then                        -- life bar: under the menu, or it covers Diana's face
            local c, x, y = {}, 11.0 * s, -0.12 * dist
            for i = 1, 3 do c[i] = h.c[i] + h.r[i] * x + h.u[i] * y + h.f[i] * k end
            return write_matrix_gui(t, h.r, h.u, h.f, c, s)
        end
        if bend then return curved(h.r, h.u, h.f, h.c) end
        write_matrix_gui(t, h.r, h.u, h.f, { h.c[1] + h.f[1] * k, h.c[2] + h.f[2] * k, h.c[3] + h.f[3] * k }, s)
        return
    end
    local cs, sn = math.cos(M.hud_turn or 0), math.sin(M.hud_turn or 0)
    local fx, fz, rx, rz = p.fx * cs + p.rx * sn, p.fz * cs + p.rz * sn, p.rx * cs - p.fx * sn, p.rz * cs - p.fz * sn
    if bend then return curved({ rx, 0, rz }, { 0, 1, 0 }, { fx, 0, fz }, { p.x, p.y, p.z }) end
    write_matrix_gui(t, { rx, 0, rz }, { 0, 1, 0 }, { fx, 0, fz }, { p.x + fx * k, p.y, p.z + fz * k }, s)
end

-- ui21x1 are drawn into textures shown by the ui21x0 panels. REFramework turns every Screen GUI into a
-- floating one, which leaves those textures empty. Put them back (REFramework restores the rest afterwards).
local function keep_texture(el, t)
    local v = el:call("get_View")
    if v:call("get_ViewType") ~= 1 then return end
    v:call("set_ViewType", 0)
    v:call("set_Detonemap", false)
    local o = M.wm_off
    for i = 0, 15 do t:write_float(o + i * 4, i % 5 == 0 and 1 or 0) end
    M.tex_n = (M.tex_n or 0) + 1
end

-- Drawn with no size: invisible for this frame only, the game's own state is not touched.
local function shrink(t)
    for i = 0, 11 do t:write_float(M.wm_off + i * 4, 0) end
end

local RETICLES = { ui2001Gui = true, ui2004Gui = true, ui2005Gui = true, ui2006Gui = true }
local function place_reticle(t, at)
    local p, a = M.pose, at or M.aim
    local d = { a.x - p.x, a.y - p.y, a.z - p.z }
    local l = math.sqrt(d[1] ^ 2 + d[2] ^ 2 + d[3] ^ 2)
    local h = math.sqrt(d[1] ^ 2 + d[3] ^ 2)
    if l < (at and 0.1 or 0.3) or h < 0.05 then return end
    local n = { d[1] / l, d[2] / l, d[3] / l }
    local r = { -d[3] / h, 0, d[1] / h }
    local u = { -r[3] * n[2], r[3] * n[1] - r[1] * n[3], r[1] * n[2] }
    local k = math.min(l, 40)
    write_matrix(t, r, u, n, { p.x + n[1] * k, p.y + n[2] * k, p.z + n[3] * k }, M.cfg.reticle_size * k / (at and 3 or 12))      -- the fingertip dot is tiny in the game
    M.ret_n = (M.ret_n or 0) + 1
end

-- The weapon's reticle (ui2001) always stays with the weapon. The mark on the fingertip is another piece, the game's
-- centre dot (ui2004), which it leaves switched off while aiming: on only while the finger is at the hacking panel.
function M.finger_dot()
    if M.cfg.native_hack and _G.pvn and pvn.finger_dot then pvn.finger_dot(M); return end
    local on = M.cfg.enabled and M.active and M.cfg.hack_mark and M.tip_at and os.clock() - M.tip_at < 0.2
    local d = M.dot
    if on and not d then
        local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
        for _, g in pairs(scene:call("findComponents(System.Type)", sdk.typeof("via.gui.GUI")):get_elements()) do
            local go = g:call("get_GameObject")
            if go:call("get_Name") == "ui2004Gui" then
                local c = g:call("get_View"):call("get_Child")
                while c and c:call("get_Name") ~= "main" do c = c:call("get_Next") end
                if c then M.dot = { go = go:add_ref(), main = c:add_ref(), draw = go:call("get_DrawSelf"), state = c:call("get_PlayState") } end
                break
            end
        end
        d = M.dot
    end
    if not d then return end
    if on then
        if not d.go:call("get_DrawSelf") then d.go:call("set_DrawSelf", true) end
        if d.main:call("get_PlayState") ~= "DEFAULT" then d.main:call("set_PlayState", "DEFAULT") end
    else
        M.dot = nil                                         -- first, so that an error cannot repeat
        d.main:call("set_PlayState", d.state); d.go:call("set_DrawSelf", d.draw)
    end
end

-- Touch hacking. A marker sits on the left index fingertip and the grid square under it (seen from the eyes) is
-- coloured; while the left grip is held at the panel the game's cursor is stepped towards that same square.
local function dot3(a, b) return a[1] * b[1] + a[2] * b[2] + a[3] * b[3] end

-- World offset of a grid square from the grid's root, where place_hack put it.
local function square_offset(hk, panel)
    local q = panel:call("get_WorldMatrix")[3]
    local X, Y, Z = (q.x - hk.q[1]) * 0.01 * hk.s, -(q.y - hk.q[2]) * 0.01 * hk.s, (q.z - hk.q[3]) * 0.01 * hk.s
    return { hk.R[1] * X + hk.u[1] * Y + hk.F[1] * Z, hk.R[2] * X + hk.u[2] * Y + hk.F[2] * Z, hk.R[3] * X + hk.u[3] * Y + hk.F[3] * Z }
end

local HAND = { "L_Hand" }
for _, f in ipairs({ "Thumb", "Index", "Middle", "Ring", "Pinky" }) do for i = 1, 3 do HAND[#HAND + 1] = "L_" .. f .. "F" .. i end end
-- Where the hand's joints fall on the panel, seen from the eyes: { x, y } along the panel's right and up.
local function hand_on_panel(hk, body)
    local e, out = M.pose, {}
    local plane = { hk.c[1] - e.x, hk.c[2] - e.y, hk.c[3] - e.z }
    local far = dot3(plane, hk.n)
    for _, name in ipairs(HAND) do
        local j = body:call("getJointByName", name)
        local w = j and j:call("get_Position")
        if w then
            local d = { w.x - e.x, w.y - e.y, w.z - e.z }
            local down = dot3(d, hk.n)
            if down > 0.05 then
                local t = far / down
                local h = { d[1] * t - plane[1], d[2] * t - plane[2], d[3] * t - plane[3] }
                out[#out + 1] = { dot3(h, hk.r), dot3(h, hk.u) }
            end
        end
    end
    return out
end

-- The finger's path over the squares. The player draws it square by square: only a square beside the last one (not
-- diagonal) is taken, nothing is filled in for a jump. The points between two frames are walked, so a fast swipe over
-- neighbouring squares loses none.
-- path: squares still to visit; cells: every square { at, x, y }; cur: the cursor's square; a, b: finger before and now.
-- Returns nothing between squares; else whether the square under b was refused (skipped to), and that square.
function M.path_add(path, cells, cur, a, b, step)
    local function push(c)
        if c.at == cur.at then for i = #path, 1, -1 do path[i] = nil end return end
        for i = 1, #path do
            if path[i].at == c.at then for k = #path, i + 1, -1 do path[k] = nil end return end   -- went back: undo the detour
        end
        path[#path + 1] = c
    end
    local function find(x, y, reach)
        local best, hit = reach, nil
        for _, c in ipairs(cells) do
            local d = math.max(math.abs(c.x - x), math.abs(c.y - y))
            if d < best then best, hit = d, c end
        end
        return hit
    end
    local n = math.max(1, math.ceil(math.max(math.abs(b.x - a.x), math.abs(b.y - a.y)) / (step * 0.2)))
    local c
    for k = 1, n do
        local x, y = a.x + (b.x - a.x) * k / n, a.y + (b.y - a.y) * k / n
        c = find(x, y, step * 0.42)                             -- the edge between two squares belongs to neither
        local last = path[#path] or cur
        if c and c.at ~= last.at and math.abs(c.x - last.x) + math.abs(c.y - last.y) < step * 1.5 then push(c) end
    end
    if c then return c.at ~= (path[#path] or cur).at, c end
end
-- The square the finger jumped to turns red (nil: none does). Every square has a hidden red layer of the game's own,
-- "pre_decrease": it is shown with its rectangle made solid (via.Color is 0xAABBGGRR, the game keeps it at alpha 0).
function M.mark_wrong(panel)
    local r = M.red
    if r and (not panel or r.at ~= panel:get_address()) then
        pcall(function() r.rect:call("set_Color", r.old); r.layer:call("set_Visible", false) end)
        M.red = nil
    end
    if not panel then return end
    if not M.red then
        local layer = panel:call("get_Child")
        while layer and layer:call("get_Name") ~= "pre_decrease" do layer = layer:call("get_Next") end
        local rect = layer and layer:call("get_Child")
        if not rect then return end
        M.red = { at = panel:get_address(), layer = layer:add_ref(), rect = rect:add_ref(), old = rect:call("get_Color") }
    end
    local col = ValueType.new(sdk.find_type_definition("via.Color"))
    col.rgba = 0xC82C00EA
    M.red.layer:call("set_Visible", true)
    M.red.rect:call("set_Color", col)
end
-- Drops the squares already reached and tells which button leads to the next one.
function M.path_next(path, cur)
    for i = #path, 1, -1 do
        if path[i].at == cur.at then for _ = 1, i do table.remove(path, 1) end break end
    end
    local c = path[1]
    if not c then return end
    local dx, dy = c.x - cur.x, c.y - cur.y
    if math.abs(dx) > math.abs(dy) then return dx > 0 and "B" or "X", dx, dy end
    return dy > 0 and "Y" or "A", dx, dy
end

-- The blue hacking beam starts at an object the game keeps in Diana's hand ("Aim"), turned to the target. The game puts it
-- there in every UpdateConstraintsEnd and the beam reads it in UpdateEffect, so it is moved in between to just behind the
-- hacking panel: from the hand or the finger it would cross in front of the panel.
-- Nothing to give back: without this the game's own place is there again in the next frame.
function M.beam()
    if M.cfg.native_hack and _G.pvn and pvn.beam then pvn.beam(M); return end
    local hk = M.hk
    if not (hk and M.cfg.enabled and M.active and M.cfg.hack and M.cfg.beam_panel) then return end
    if os.clock() - (hk.t or 0) > 3 then return end               -- place of an old panel; the last effects outlive theirs a little
    local now = os.clock()
    if now - (M.beam_t or 0) > 1 then
        M.beam_t = now
        local scene = sdk.call_native_func(sdk.get_native_singleton("via.SceneManager"), sdk.find_type_definition("via.SceneManager"), "get_CurrentScene()")
        local all = scene and scene:call("findComponents(System.Type)", sdk.typeof("app.Ch05000Updater"))
        local up = all and all:get_size() > 0 and all:get_element(0)
        local line = up and up:call("get_LineEffectController")
        M.beam_line = line and line:add_ref() or nil
    end
    local line = M.beam_line
    if not line or line:get_field("_State") ~= 1 then return end       -- 1: hacking
    local aim = line:get_field("_AimObjectController")
    local go = aim and aim:get_field("_AimObject")
    if not go then return end
    local to, t = aim:get_field("_CurrentTargetPos"), go:call("get_Transform")
    local x, y, z = hk.c[1] + hk.n[1] * 0.05, hk.c[2] + hk.n[2] * 0.05, hk.c[3] + hk.n[3] * 0.05     -- n points away from the eyes
    t:call("set_Position", Vector3f.new(x, y, z))
    local dx, dy, dz = to.x - x, to.y - y, to.z - z
    local l = math.sqrt(dx * dx + dy * dy + dz * dz)
    if l < 0.05 or dz / l < -0.9999 then return end
    local w = 1 + dz / l                                        -- shortest turn from +Z to the target
    local n = math.sqrt(w * w + (dx * dx + dy * dy) / (l * l))
    t:call("set_Rotation", Quaternion.new(w / n, -dy / l / n, dx / l / n, 0))
    M.beam_n = (M.beam_n or 0) + 1
end

-- Door lock (ui3500): touching the lit arc presses the button written on it. The moment is still the player's, the game
-- judges it as if the button had been pressed. One press per touch: for the next arc lift the finger or slide it over.
local RING_BTN = { [0] = "Y", "B", "A", "X" }                -- app.PuzzleButtonTiming.Way: up, right, down, left
function M.finger_ring(go, el)
    M.ring_at = os.clock()
    local c = go:call("getComponent(System.Type)", sdk.typeof("app.GuiBehaviorV2")):get_field("<_Control>k__BackingField")
    local param = c and c:get_field("_Param")
    local hk, now, T = M.hk, os.clock(), M.ring_touch
    M.ring = nil
    local tr = player_transform()
    local body = tr and child_named(tr, "Body")
    local j2, j3 = body and body:call("getJointByName", "L_IndexF2"), body and body:call("getJointByName", "L_IndexF3")
    if not (param and hk and M.pose and j2 and j3 and M.touch_mode) then M.ring_touch = nil; return end
    local n = param:call("get_CurrentCircle")
    if n < 0 or n >= param:call("get_CircleNum") then return end
    local way = param:call("get_InputCommands"):call("GetValue", n)
    way = type(way) == "number" and way or way:get_field("value__")
    local k = c:get_field("_PuzzlePanel")
    for _, name in ipairs({ n == 0 and "PNL_Puzzle" or "PNL_Puzzle" .. n, "circle", "button", "circle" }) do
        k = k and child(k, name)
    end
    if not k then return end
    -- The button sits in the middle of its arc: its distance from the centre is the ring's, the side comes from the game.
    local g, o = k:call("get_GlobalPosition"), k:call("get_Parent"):call("get_GlobalPosition")
    local rb = math.sqrt((g.x - o.x) ^ 2 + (g.y - o.y) ^ 2 + (g.z - o.z) ^ 2) * 0.01 * hk.s
    local bx, by = way == 1 and rb or way == 3 and -rb or 0, way == 0 and rb or way == 2 and -rb or 0
    local a, b = j2:call("get_Position"), j3:call("get_Position")
    local e, t = { M.pose.x, M.pose.y, M.pose.z }, M.cfg.tip
    local tip = { b.x + (b.x - a.x) * t, b.y + (b.y - a.y) * t, b.z + (b.z - a.z) * t }
    local d, plane = { tip[1] - e[1], tip[2] - e[2], tip[3] - e[3] }, { hk.c[1] - e[1], hk.c[2] - e[2], hk.c[3] - e[3] }
    local down, far = dot3(d, hk.n), dot3(plane, hk.n)
    local depth = down - far                                -- negative: finger in front of the panel
    if down <= 0.05 or depth < -0.30 then M.ring_touch = nil; return end
    M.tip, M.tip_at, M.near_at = tip, now, now
    local h = {}
    for i = 1, 3 do h[i] = d[i] * far / down - plane[i] end
    local x, y = dot3(h, hk.r), dot3(h, hk.u)
    local rf = math.sqrt(x * x + y * y)
    local off = math.deg(math.acos(math.max(-1, math.min(1, (x * bx + y * by) / math.max(1e-6, rb * rf)))))
    local over = rb > 0.005 and rf > rb * 0.6 and rf < rb * 1.4 + 0.01 and off < 55
    M.ring = { n = n, way = way, depth = depth, off = off, rf = rf, rb = rb, over = over }
    if depth < -0.03 or depth > 0.10 then M.ring_touch = nil; return end
    if T and (x - T.x) ^ 2 + (y - T.y) ^ 2 > 0.015 ^ 2 and n > T.n then T = nil end      -- solved or failed (back to the first ring): lift first
    if T or not over then return end
    M.ring_touch = { x = x, y = y, n = n }
    M.ring_tap = { btn = RING_BTN[way], till = now + 0.08 }
    M.ring_taps = (M.ring_taps or 0) + 1
    pcall(function() vrmod:trigger_haptic_vibration(0, 0.05, 160, 0.8, vrmod:get_left_joystick()) end)
end
function M.finger(go)
    M.finger_dir = nil
    local cells, point = {}, nil
    local hk, hit, depth = M.hk, nil, nil
    local squares = {}
    local tr = player_transform()
    local body = tr and child_named(tr, "Body")
    local j2, j3 = body and body:call("getJointByName", "L_IndexF2"), body and body:call("getJointByName", "L_IndexF3")
    local c = go:call("getComponent(System.Type)", sdk.typeof("app.GuiBehaviorV2")):get_field("<_Control>k__BackingField")
    local cursor = c and c:get_field("_CursorGuiCurr")
    local target = cursor and cursor:get_field("<_Target>k__BackingField")
    target = target and target:get_field("_Root")
    local accessor = c and c:get_field("_Grids")
    local grids = accessor and accessor:get_field("_Grids")
    if hk and M.pose and j2 and j3 and grids and M.aim_held then
        local a, b = j2:call("get_Position"), j3:call("get_Position")
        local e = { M.pose.x, M.pose.y, M.pose.z }
        local k = M.cfg.tip                                    -- how far past the last joint the fingertip is
        local tip = { b.x + (b.x - a.x) * k, b.y + (b.y - a.y) * k, b.z + (b.z - a.z) * k }
        local d = { tip[1] - e[1], tip[2] - e[2], tip[3] - e[3] }
        local plane = { hk.c[1] - e[1], hk.c[2] - e[2], hk.c[3] - e[3] }
        local down = dot3(d, hk.n)
        depth = down - dot3(plane, hk.n)                       -- negative: finger in front of the panel
        if down > 0.05 and depth > -0.30 then
            M.tip, M.tip_at, M.near_at = tip, os.clock(), os.clock()
            local t = dot3(plane, hk.n) / down
            local h = { d[1] * t - plane[1], d[2] * t - plane[2], d[3] * t - plane[3] }
            local hx, hy, best = dot3(h, hk.r), dot3(h, hk.u), 0.55 * 0.9 * hk.s   -- squares are 0.9 m apart at scale 1
            point = { x = hx, y = hy }
            local hand = M.cfg.hand_front and hand_on_panel(hk, body) or {}
            local reach = 0.5 * 0.9 * hk.s + 0.012              -- half a square plus the thickness of a finger
            for i = 0, grids:call("GetLength", 0) - 1 do
                for n = 0, grids:call("GetLength", 1) - 1 do
                    local cell = grids:call("Get", i, n)
                    local panel = cell and cell:get_field("_Root")
                    if panel and panel:call("get_Visible") then
                        local w = square_offset(hk, panel)
                        local px, py, over = dot3(w, hk.r), dot3(w, hk.u), false
                        for _, q in ipairs(hand) do
                            if math.abs(q[1] - px) < reach and math.abs(q[2] - py) < reach then over = true break end
                        end
                        squares[#squares + 1] = { panel, over }
                        cells[#cells + 1] = { at = panel:get_address(), x = px, y = py }
                        local dist = math.max(math.abs(dot3(w, hk.r) - hx), math.abs(dot3(w, hk.u) - hy))
                        -- the square already marked holds on until the finger is clearly past its edge
                        if M.marked and M.marked:get_address() == panel:get_address() then dist = dist - 0.12 * 0.9 * hk.s end
                        if dist < best then best, hit = dist, panel end
                    end
                end
            end
        end
    end

    -- Squares over the hand fade out, the one under the fingertip stays half visible, the rest come back.
    local faded = {}
    for _, q in ipairs(squares) do
        if q[2] then
            local at = q[1]:get_address()
            faded[at] = (M.faded and M.faded[at]) or q[1]:add_ref()
            q[1]:call("set_ColorScale", Vector4f.new(1, 1, 1, hit and hit:get_address() == at and 0.5 or M.cfg.covered))
        end
    end
    for at, panel in pairs(M.faded or {}) do
        if not faded[at] then pcall(function() panel:call("set_ColorScale", Vector4f.new(1, 1, 1, 1)) end) end
    end
    M.faded = faded
    M.fade_n = 0; for _ in pairs(faded) do M.fade_n = M.fade_n + 1 end
    -- Colour: only the square under the finger.
    if M.marked and (not hit or M.marked:get_address() ~= hit:get_address()) then
        pcall(function() M.marked:call("set_ColorOffset", Vector3f.new(0, 0, 0)) end); M.marked = nil
    end
    if hit and M.cfg.hack_mark then
        hit:call("set_ColorOffset", Vector3f.new(0.1, 0.8, 0.9)); M.marked = M.marked or hit:add_ref(); M.mark_n = (M.mark_n or 0) + 1
    end

    -- Touch: buzz on reaching the panel, a tick on each cursor step, and the direction to press.
    -- Once touching, a wider depth is accepted: a fast swipe never stays at the same depth.
    local near, far = -0.03, 0.06
    if M.touching then near, far = -0.05, 0.10 end
    local on = M.cfg.hack_touch and M.touch_mode and point and target and depth >= near and depth <= far
    local function buzz(time, amp) pcall(function() vrmod:trigger_haptic_vibration(0, time, 160, amp, vrmod:get_left_joystick()) end); M.buzz_n = (M.buzz_n or 0) + 1 end
    M.touch = { depth = depth, dx = 0, dy = 0 }
    local now = os.clock()
    if on then M.on_at = now end
    -- The finger may already be gone while the cursor still has squares to visit.
    local draining = not on and M.touch_mode and target and M.path and #M.path > 0 and now - (M.on_at or 0) < 0.6
    if not on and not draining then
        M.touching, M.cell, M.path, M.last_point, M.wrong = false, nil, nil, nil, nil
        M.mark_wrong(nil)
        return
    end
    local at = target:get_address()
    if on and not M.touching then buzz(0.05, 0.6) elseif M.cell and M.cell ~= at then buzz(0.025, 1.0) end
    if M.cell ~= at then M.moved_at = now end
    M.touching, M.cell = on and true or false, at
    local from = square_offset(hk, target)
    local cur = { at = at, x = dot3(from, hk.r), y = dot3(from, hk.u) }
    M.path = M.path or {}
    if #M.path == 0 then M.moved_at = now end
    if on then
        local wrong, c = M.path_add(M.path, cells, cur, M.last_point or point, point, 0.9 * hk.s)
        M.last_point = point
        if wrong ~= nil then                                    -- between two squares the last answer stands
            if wrong and not M.wrong then                       -- skipped a square: one long, low shake
                pcall(function() vrmod:trigger_haptic_vibration(0, 0.3, 40, 1.0, vrmod:get_left_joystick()) end)
                M.wrong_n = (M.wrong_n or 0) + 1
            end
            M.wrong = wrong and c.at or nil
        end
    else M.last_point, M.wrong = nil, nil end
    local red
    for i, c in ipairs(cells) do if c.at == M.wrong then red = squares[i][1] end end
    M.mark_wrong(red)
    -- The cursor refuses a square (a wall, or its own trail): the drawing stops there, the finger has to go back.
    if #M.path > 0 and now - M.moved_at > 0.4 then M.path = {}; M.moved_at = now end
    local dir, dx, dy = M.path_next(M.path, cur)
    M.finger_dir, M.touch.dx, M.touch.dy = dir, dx or 0, dy or 0
    M.path_max = math.max(M.path_max or 0, #M.path)
end

-- A hand pointing ("L" by default, "R" mirrored), with the flexion angles of the user's RE5 VR mod (finger_anim.h): index straight, the other
-- three closed. Absolute angles from the straight joint, about local Z (negative closes the left hand).
local POINT = { Index = { 4, 2, 2 }, Middle = { 75, 86, 86 }, Ring = { 78, 92, 85 }, Pinky = { 88, 93, 72 } }
function M.point_hand(side)
    if M.cfg.native_pad and _G.pvn and pvn.point then pvn.point(side or "L", M); return end
    side = side or "L"
    local turn = side == "L" and -1 or 1
    -- The joints live on the character's root; the "Body" mesh only copies them, so writes there do nothing.
    local body = player_transform()
    if not body then return end
    for finger, angles in pairs(POINT) do
        for i = 1, 3 do
            local j = body:call("getJointByName", side .. "_" .. finger .. "F" .. i)
            local a = math.rad(turn * angles[i]) / 2
            if j then j:call("set_LocalRotation", Quaternion.new(math.cos(a), 0, 0, math.sin(a))) end
        end
    end
end

-- The hacking panels are drawn over the hand by the game's GuiCamera, and a depth test there shreds them. What hid the
-- hand were the dark plates behind the grid: they are switched off here, and M.finger fades the squares over the hand.
local PLATES = { bk = true, blur = true, bg = true, BG = true }
-- "Damage up" flash of the hacking screen (an effect drawn into a texture): its particles do not shrink with the panel and
-- showed as a big spiky ball over the damage number. Hidden.
local function hide_burst(el)
    local k = child(child(child(el:call("get_View"), "main"), "layout"), "VFXtex")
    if k and not k:call("get_ForceInvisible") then k:call("set_ForceInvisible", true) end
end

local function clear_plates(el)
    local view = el:call("get_View")
    local at = view:get_address()
    M.plates = M.plates or {}
    if not M.plates[at] then
        local found = {}
        local function walk(k, depth)
            while k do
                local name = k:call("get_Name")
                if PLATES[name] then found[#found + 1] = k:add_ref()
                elseif depth < 3 and (name == "main" or name == "layout" or name == "puzzle") then
                    local ok, child = pcall(k.call, k, "get_Child")
                    if ok and child then walk(child, depth + 1) end
                end
                k = k:call("get_Next")
            end
        end
        walk(view:call("get_Child"), 0)
        M.plates[at] = found
    end
    local off = M.cfg.hand_front and true or false
    for _, k in ipairs(M.plates[at]) do
        if k:call("get_ForceInvisible") ~= off then k:call("set_ForceInvisible", off) end
    end
end

function M.gui(el)
    if M.compare then return end
    if not M.wm_off or not vrmod or not vrmod:is_hmd_active() then
        if M.back and el:call("get_GameObject"):call("get_Name") == "ui0200Gui" then pcall(fill_back, el) end
        return
    end
    local N = native()
    if N and N.gui then                                     -- all of it in C++, except the hacking screens
        local e = vrmod:get_current_eye_transform(false)[3]
        local ok, done = pcall(N.gui, el:get_address(), M, e.x, e.y, e.z)
        if not ok then M.native_err = tostring(done) elseif done then return end
    end
    local go, name, at                                      -- at: the transform's address, when the name came from C++
    if N then name, at = N.name(el:get_address())
    else
        go = el:call("get_GameObject")
        name = go:call("get_Name")
    end
    local function object() go = go or el:call("get_GameObject"); return go end
    if M.back and name == "ui0200Gui" and not (M.cfg.text_lock and M.cfg.enabled) then pcall(fill_back, el) end
    local mark = MARKERS[name]
    if name == "ui2020Gui" and M.cfg.text_lock then         -- interaction button: only the one with a text has the fixed spot
        local ok, g = pcall(prompt_anchor, name, el)
        mark = ok and not g
    end
    if mark and M.cfg.enabled then
        local ok, done = pcall(place_marker, name, object():call("get_Transform"), el)
        if not ok then M.marker_err = tostring(done) elseif done then return end
    end
    if name == "ui2030Gui" and M.cfg.text_lock and M.cfg.enabled then
        local ok, e = pcall(fill_view, object():call("get_Transform"))
        if ok then return end
        M.marker_err = tostring(e)
    end
    if name == "ui4000Gui" and M.active and M.cfg.text_lock and M.cfg.enabled then
        local ok, e = pcall(M.objectives, el)
        if ok then return end
        M.marker_err = tostring(e)
    end
    -- World screens that are objects of the scene (lock hologram on doors, hack mark): left where the game puts them.
    -- lock_text takes anything within 1.5 m, so up close they stuck to the headset.
    if name == "ui3300Gui" or name == "ui6050Gui" then return end
    -- Texts are locked in cutscenes and menus too, when the first person view is off.
    if M.cfg.text_lock and M.cfg.enabled and not RETICLES[name] and not name:match("^ui21%d%dGui$") and name ~= "ui3400Gui" and name ~= "ui3510Gui" and name ~= "ui3500Gui" then
        local s = lock_text(name, at or go:call("get_Transform"), el)
        if name == "ui0200Gui" and s then
            local ok, e = pcall(fill_back, el, s)
            if not ok then M.back_err = tostring(e) end
        end
        return
    end
    object()
    -- Shelter menus: what is left of the status panels (bottom lines, effects) was glued to the eyes; it stays with the menu.
    if not M.active and M.cfg.menu_side and M.cfg.hud and M.cfg.enabled and M.flat and M.side_at
        and os.clock() - M.flat.t < 0.2 and os.clock() - M.side_at < 0.2 then
        if name:match("^ui21%d1Gui$") then keep_texture(el, go:call("get_Transform"))
        elseif name:match("^ui21%d0Gui$") and el:call("get_View"):call("get_ViewType") == 1 then
            place_hud(name, el, go:call("get_Transform"), M.flat); M.side_hud = (M.side_hud or 0) + 1
        end
        return
    end
    if M.load_active and (RETICLES[name] or name:match("^ui21%d0Gui$")) then
        shrink(go:call("get_Transform")); return
    end
    if not M.active or not M.pose or not M.hand then return end
    if RETICLES[name] then
        local tip = M.dot and name == "ui2004Gui" and M.tip
        if tip then place_reticle(go:call("get_Transform"), { x = tip[1], y = tip[2], z = tip[3] })
        elseif M.cfg.reticle and M.aim then place_reticle(go:call("get_Transform")) end
    elseif name:match("^ui21%d1Gui$") then
        keep_texture(el, go:call("get_Transform"))
    elseif name == "ui3400Gui" then
        if M.cfg.hack then
            place_hack(grid_root(go), go:call("get_Transform"), 4.2); M.hack_n = (M.hack_n or 0) + 1
            clear_plates(el)
            pcall(hide_burst, el)
            M.grid_at = os.clock()
            local ok, e = pcall(M.finger, go)
            if not ok then M.finger_err = tostring(e) end
            hack_camera(el)
        end
    elseif name == "ui3510Gui" then
        if M.cfg.hack then place_hack(buttons_root(el), go:call("get_Transform"), 5.2); clear_plates(el); hack_camera(el); M.btn_n = (M.btn_n or 0) + 1 end
    elseif name == "ui3500Gui" then                         -- door lock: rings to line up, same tree as ui3510, 6.6 m wide
        if M.cfg.hack then place_hack(buttons_root(el), go:call("get_Transform"), 6.6); hack_camera(el); M.ring_n = (M.ring_n or 0) + 1
            local ok, e = pcall(M.finger_ring, go, el)
            if not ok then M.ring_err = tostring(e) end
        end
    elseif M.cfg.hud and name:match("^ui21%d0Gui$") and el:call("get_View"):call("get_ViewType") == 1 then
        -- The status panels sit right behind the hacking screen: hide them while it is open.
        if M.cfg.hack and M.hack_at and os.clock() - M.hack_at < 0.3 then
            shrink(go:call("get_Transform")); M.hid_n = (M.hid_n or 0) + 1
        else
            place_hud(name, el, go:call("get_Transform")); M.hud_n = (M.hud_n or 0) + 1
        end
    end
end

function M.gui_ptr(addr)
    local el = sdk.to_managed_object(addr)
    if not el then return end
    local ok, e = pcall(M.gui, el)
    if not ok then M.gui_err = tostring(e) end
end

function M.recoil() return M.active and M.cfg.no_recoil end

-- Stage change: goes to any checkpoint of the game (except two unnamed ones, which drop the player into the void), also ones not reached yet. The game would then write that place
-- over the player's save, so from the first trip on nothing is saved. Saving comes back when a save is loaded
-- (title screen, Continue) or on the title screen. The flag is in the config because a script reset loses the hooks.
local STAGES = {
    { 1645254198, "Plataforma da Usina de Energia" }, { 1361352118, "Portao do Setor Restrito" }, { 2714184477, "Saguao de Controle Principal" },
    { 3541912467, "Sala de Controle Principal" }, { 4037775730, "Plataforma da Area de Testes" }, { 2371972406, "Passagem de Interconexao" },
    { 1149244495, "Praca da Torre de Comunicacao" }, { 933613644, "Entrada do Shopping Center" }, { 2928343092, "Controle de Reciclagem" },
    { 3810680007, "Ala dos Escritorios" }, { 991624878, "Plataforma do Domo Terrestre" }, { 3973068180, "Elevador Central" },
    { 600897224, "Andar Superior do Elevador Central" }, { 3537329642, "Laboratorio de Analises Ambientais" }, { 1697807530, "Lab. de Simulacao Meteorologica" },
    { 1785333834, "Laboratorio de Cultivo" },
    { 1187361356, "Laboratorio de Geociencias" }, { 3574895853, "Camara Subterranea de Cultivo" }, { 3825452439, "Plataforma da Mina" },
    { 712228358, "Sala de Controle do Guindaste" }, { 4086424444, "Entrada do Galpao" }, { 1856608608, "Saida do Galpao" },
    { 3147969571, "Sala de Controle da Mina" }, { 633489197, "Gestao de Logistica" }, { 1481931068, "Acesso a Torre" },
    { 3340265077, "Acesso a Matriz" }, { 683479306, "Plataforma do Porto Central" }, { 1302555139, "Terminal de Carga" },
    { 1076526282, "Portao do Setor de Pesquisa" }, { 854773287, "Saguao do Setor de Pesquisa" }, { 3659416893, "Centro de Conexao" },
    { 703194911, "Entrada Principal do Laboratorio" }, { 1183158188, "Acesso ao Elevador Orbital" }, { 205527389, "Plataforma Oculta" },
}
local function set_visit(on)
    if (M.cfg.visit == true) == on then return end
    M.cfg.visit = on
    json.dump_file(CFG_FILE, M.cfg)
end
function M.block_saves()
    if M.save_hook then return end
    M.save_hook = true
    local d = sdk.find_type_definition("app.SaveDataManager")
    for _, sg in ipairs({ "requestSaveInternal(System.Int32, app.SaveLoadRequestArgs)", "requestSaveGameData(System.Boolean)", "saveGameData(System.Int32)" }) do
        sdk.hook(d:get_method(sg), function()
            if PVR.cfg.visit then PVR.save_skipped = (PVR.save_skipped or 0) + 1; return sdk.PreHookResult.SKIP_ORIGINAL end
        end, function(r) return r end)
    end
    sdk.hook(d:get_method("applyLoadedGameSaveData"), function() end, function(r) PVR.visit_end = true; return r end)
end
function M.stage_go()
    local st = STAGES[M.stage or 1]
    if not M.active or not M.playing() then M.stage_note = "feche o menu do jogo" return end
    local now = os.clock()
    if M.stage_ask ~= st[1] or now - (M.stage_at or 0) > 10 then
        M.stage_ask, M.stage_at, M.stage_note = st[1], now, "nada sera salvo la. Aperte A de novo para ir"
        return
    end
    M.stage_ask = nil
    if M.mine then M.enemy_remove() end
    M.block_saves(); set_visit(true)
    local c = sdk.get_managed_singleton("app.CheckPointManager")
    c:call("releasedCheckPoint", st[1])                  -- the game ignores the trip to a place not unlocked
    c:call("requestWarpStage(System.UInt32, System.Guid)", st[1], ValueType.new(sdk.find_type_definition("System.Guid")))
    M.menu_open, M.combo, M.stage_note = false, true, "nada sera salvo"
    M.trip = { to = st[1], at = now }
end
-- The game darkens the screen for the trip and leaves clearing it to the place of arrival (tram, shelter). Many places
-- do not do it when reached this way and the screen stayed black: clear it 4 s after the player can already move.
local FADE = 3617812482                                  -- app.FadeType.GameStateHash
function M.update_trip(now)
    local t = M.trip
    if not t then return end
    if now - t.at > 180 then M.trip = nil return end
    if now < (t.next or 0) then return end
    t.next = now + 0.5
    local c = sdk.get_managed_singleton("app.CheckPointManager")
    local tr = player_transform()
    if not tr or c:get_field("_LastAccessCheckPoint") ~= t.to or not M.playing() then t.here = nil return end
    local d = tr:call("get_Position") - c:call("getCheckPointInfo", t.to):call("get_WarpPos")
    if d:length() > 30 then t.here = nil return end
    t.here = t.here or now
    if now - t.here < 4 then return end
    local f = sdk.get_managed_singleton("app.FadeManager")
    if f:call("isCompletedFadeOut", FADE) then
        local a = sdk.find_type_definition("app.FadeRequestArgs"):get_method("get_Default"):call(nil)
        f:call("requestFadeIn", FADE, a, "PragmataVR", "PragmataVR")
        M.trip_cleared = (M.trip_cleared or 0) + 1
    end
    -- The game also orders the player to stand still for the trip (lock "All" of the layer PlayerOrder). Coming from the
    -- shelter the player is created again without it; from one place straight to another it stayed: no dodge, no weapon.
    M.trip = nil
    local u = tr:call("get_GameObject"):call("getComponent(System.Type)", sdk.typeof("app.Ch01000Updater"))
    u:call("get_PlayerDisablementDriver"):call("subDisablementStatus", 1152921504606846976, 1)
end
function M.update_visit()
    M.update_trip(os.clock())
    if not M.cfg.visit then M.visit_end = nil return end
    if not M.save_hook then
        if not player_transform() then set_visit(false) return end      -- game just opened: nothing to protect
        M.block_saves()
    end
    -- 303: the title screen, where the visited place is already gone (otherwise a new game would never be saved)
    local title = sdk.get_managed_singleton("app.GuiManager"):get_field("_CurrentInputLevel") == 303
    if M.visit_end or title then M.visit_end, M.stage_note, M.trip = nil, nil, nil; set_visit(false) end
end

-- In-headset menu (Y + B). A column of areas on the left, the options of one area on the right; the developer areas sit
-- together in their own marked box. A row is { label, key, help } (on/off), with min, max, step (a number), or
-- act = a function of M (a button), list = choices (with at = the field that holds the pick).
local function num(label, key, min, max, step, help) return { label, key, help, min = min, max = max, step = step } end
local PAGES = {
    { "Resolução", "Nitidez da imagem dentro do headset.", info = true,
        num("Resolução (% do headset)", "res_scale", 50, 100, 5, "Menor deixa o jogo mais leve, maior deixa mais nítido.") },
    { "Visão e conforto", "Tamanho do mundo, altura e jeito de andar.",
        num("Força do 3D", "depth3d", 0, 1, 0.1, "0 deixa a imagem plana, 1 é o 3D completo."),
        num("Escala do mundo", "world_scale", 0.5, 2, 0.05, "Muda o tamanho do cenário em relação a você."),
        num("Escala dos personagens", "char_scale", 0.5, 2, 0.05, "Muda o tamanho de Hugh, Diana e inimigos."),
        { "Altura do Hugh em pé", "stand", "Usa a altura do Hugh de pé como altura dos olhos." },
        num("Altura da visão", "up", -0.3, 0.4, 0.02, "Sobe ou desce os seus olhos."),
        num("Visão para a frente", "forward", -0.2, 0.4, 0.02, "Adianta ou recua os seus olhos."),
        { "Horizonte nivelado", "level", "A imagem não inclina junto com o personagem." },
        { "Andar para onde olha", "walk_look", "O analógico anda na direção em que você olha." },
        { "Consertar tela preta", "fix_black", "Use se a imagem ficar preta.", button = true } },
    { "HUD e textos", "Onde ficam as informações na tela e o tamanho delas.",
        num("Distância do HUD", "hud_dist", 0.6, 10, 0.2, "Quanto o HUD fica longe dos olhos."),
        num("Tamanho do HUD", "hud_size", 0.4, 1.3, 0.05, "Diminui para ver os cantos sem virar os olhos."),
        { "HUD curvo", "hud_curve", "Curva o HUD em volta de você." },
        { "HUD fixo na visão", "hud_lock", "O HUD acompanha a cabeça." },
        { "HUD volta ao andar para a frente", "hud_walk", "Ao andar, o HUD volta para a sua frente." },
        { "Textos fixos na visão", "text_lock", "Avisos e legendas acompanham a cabeça." },
        num("Tamanho dos textos", "text_size", 0.3, 1.5, 0.05, "Legendas e avisos."),
        num("Tamanho do aviso de botão", "prompt_size", 0.5, 3, 0.1, "O aviso que pede para apertar um botão.") },
    { "Armas", "Como a arma fica na mão e a troca de arma.",
        num("Inclinação da arma", "gun_pitch", 0, 110, 5, "Ajusta o ângulo da arma ao seu punho."),
        num("Peso das armas", "gun_weight", 0, 3, 0.2, "Arma pesada demora mais a seguir a mão."),
        num("Coice das armas", "gun_kick", 0, 2, 0.1, "Força do tranco ao atirar."),
        { "Sem tranco na câmera", "no_recoil", "O tiro não sacode a sua visão." },
        num("Drones para a frente", "drones_fwd", 0, 3, 0.1, "Distância em que os drones saem."),
        { "Arma sempre na mão", "hold_weapon", "Não guarda a arma." },
        { "Munição infinita", "ammo", "Teste: as armas não gastam tiros. Começa desligada quando o jogo abre." },
        { "Trocar arma segurando R3", "pick_weapon", "Segure o analógico direito e aponte a arma desejada." },
        num("Tamanho da cruz de armas", "pick_size", 0.4, 2.5, 0.1, "Tamanho do seletor de armas.") },
    { "Hacking", "Onde fica o painel de hack e o tamanho dele.",
        num("Tamanho do painel", "hack_size", 0.15, 1.0, 0.05, "Quadro maior é mais fácil de acertar com o dedo."),
        num("Distância", "hack_fwd", 0.0, 0.7, 0.02, "Aproxima ou afasta o painel."),
        num("Altura", "hack_up", -0.3, 0.6, 0.02, "Sobe ou desce o painel."),
        num("Lado", "hack_right", -0.5, 0.5, 0.02, "Move o painel para a esquerda ou direita."),
        { "Mão transparente", "hand_fade", "Deixa ver a grade atrás da mão que hackeia." } },

    { "Treino e testes", "Ferramentas de teste. Nada disto é preciso para jogar.", dev = true,
        { "Vida infinita", "god", "Sempre começa desligada quando o jogo abre." },
        { "Munição infinita", "ammo", "As armas não gastam tiros. Começa desligada quando o jogo abre." },
        { "Adicionar inimigo", "enemy_add", "Cria um inimigo de treino à sua frente.", act = "enemy_add", note = "enemy_note" },
        { "Remover meus inimigos", "enemy_remove", "Tira os inimigos que você criou.", act = "enemy_remove", note = "enemy_note" },
        { "Inimigos de treino reagem", "enemy_ai", "Liga a inteligência dos inimigos de treino." },
        { "Visitar fase", "stage_go", "Vai a outra fase sem salvar nada.", act = "stage_go", list = STAGES, at = "stage", note = "stage_note" },
        { "Comparar com tela plana", "compare", "Mostra o jogo sem o mod, para comparar.", act = "toggle_compare", note = "compare_note" } },
    { "Corpo e mãos", "Base do mod. Deixe tudo ligado.", dev = true,
        { "Primeira pessoa", "enabled", "Desligar tira a câmera dos olhos do Hugh." },
        { "Controles do Quest", "quest", "Desligar deixa os controles sem função." },
        { "Mão direita e arma no controle", "gun_hand", "A mão direita segue o seu controle." },
        { "Mão esquerda no controle", "left_hand", "A mão esquerda segue o seu controle." },
        { "Só as mãos", "only_hands", "Esconde corpo e braços." },
        { "Esconder a cabeça", "hide_head", "Impede ver a cabeça por dentro." },
        { "Esconder a Diana", "hide_partner", "Ela não fica na frente dos olhos." },
        { "Personagem de frente para o olhar", "face_view", "O corpo vira junto com a sua visão." },
        { "Mira no ponto do tiro", "reticle", "Mostra onde o tiro vai bater." } },
    { "Base do hacking", "Base do mod. Deixe tudo ligado.", dev = true,
        { "Hacking em VR", "hack", "Painel de hack na mão esquerda." },
        { "Hacking com o dedo", "hack_touch", "Desenha o caminho com o dedo." },
        { "Painel parado", "hack_fixed", "O painel não treme junto com a mão." },
        { "Alvo segue a arma", "hack_aim", "O alvo do hack é quem a arma aponta." },
        { "Feixe sai do painel", "beam_panel", "Liga o feixe ao painel." },
        { "Mão na frente do painel", "hand_over", "O painel não cobre a sua mão." },
        { "Marcar ponta do dedo", "hack_mark", "Ponto que mostra onde o dedo toca." },
        num("Ajuste da ponta do dedo", "tip", 0, 2.5, 0.1, "Só para calibrar o toque.") },
    { "Telas e menus", "Base do mod. Deixe tudo ligado.", dev = true,
        { "HUD perto", "hud", "Traz o HUD do jogo para dentro do VR." },
        { "HUD sem desfoque", "hud_no_blur", "Tira as manchas coloridas atrás do HUD." },
        { "Câmera reta em menus e cenas", "flat_cam", "Evita a imagem torta." },
        { "Menu do abrigo ao lado do Hugh", "menu_side", "O menu fica parado na sala." },
        { "Tela inicial só com a sala", "title_room", "Ajuste da tela de título." },
        { "Carregamento em tela preta", "black_load", "Evita enjoo ao carregar." } },
    { "Desempenho", "Economias de processamento. Deixe tudo ligado.", dev = true,
        { "Esconder painel de itens", "hide_ui2120", "Ganha quadros." },
        { "Pular fades invisíveis", "hide_idle_fades", "Ganha quadros." },
        { "Sombras só de perto", "opt_far_shadows", "Ganha quadros." },
        { "Cortar efeitos extras", "opt_dead_fx", "Ganha quadros." },
        { "Cortar volumes ocultos", "opt_vol_occl", "Ganha quadros." },
        { "Afinidade do processador", "opt_cpu_affinity", "Ajuste para o Xeon E5-2670 v3." } },
    { "Motor C++", "Partes do mod em C++. Deixe tudo ligado.", dev = true,
        { "Telas", "native", "Desligado usa o script, mais lento." },
        { "Mãos e armas", "native_hands", "Desligado usa o script, mais lento." },
        { "Câmera e mira", "native_body", "Desligado usa o script, mais lento." },
        { "Controle", "native_pad", "Desligado usa o script, mais lento." },
        { "Extras", "native_extra", "Desligado usa o script, mais lento." },
        { "Hack", "native_hack", "Desligado usa o script, mais lento." } },
}
-- A page table: name, subtitle, then its rows.
local function rows_of(p) return #p - 2 end
local function row_of(p, i) return p[i + 2] end

-- Flat view for comparing: the mod steps aside and our rebuilt REFramework stops changing how the picture is drawn,
-- so the headset shows the game as it is (still picture, one camera for both eyes). Never saved to the config.
function M.toggle_compare(on)
    if on == nil then on = not M.compare end
    vrmod:set_flat_view(on)                  -- errors with a DLL without it: the menu then shows "falhou"
    M.compare = on
    M.compare_note = on and "ligada" or "desligada"
end
pcall(function() vrmod:set_flat_view(M.compare == true) end)

-- Stick up/down moves, right or A goes into the area, left/right changes a value, B goes back and then closes.
-- The triggers jump from area to area.
function M.menu_input(q)
    local now = os.clock()
    local x = math.abs(q.lx or 0) > math.abs(q.rx or 0) and q.lx or q.rx or 0
    local y = math.abs(q.ly or 0) > math.abs(q.ry or 0) and q.ly or q.ry or 0
    M.menu_page = math.min(M.menu_page or 1, #PAGES)
    local page = PAGES[M.menu_page]
    M.menu_row = math.min(M.menu_row or 1, rows_of(page))
    local function go_page(d) M.menu_page, M.menu_row = (M.menu_page - 1 + d) % #PAGES + 1, 1 end
    local function save() json.dump_file(CFG_FILE, M.cfg) end

    local jump = q.RT and 1 or q.RB and -1 or nil          -- right and left trigger
    if jump and not M.jump_prev then go_page(jump) end
    M.jump_prev = jump ~= nil

    local dir
    if math.abs(x) < 0.6 and math.abs(y) < 0.6 then M.nav_next = nil
    elseif not M.nav_next or now >= M.nav_next then
        M.nav_next = now + 0.22
        if math.abs(y) > math.abs(x) then dir = y > 0 and "up" or "down" else dir = x > 0 and "right" or "left" end
    end
    local a, b = q.A and not M.a_prev, q.B and not M.b_prev and not q.Y and not M.combo

    if not M.menu_in then
        if dir == "up" then go_page(-1) elseif dir == "down" then go_page(1)
        elseif dir == "right" or a then M.menu_in, M.menu_row = true, 1 end
        if b then M.menu_open, M.combo = false, true end
        return
    end

    page = PAGES[M.menu_page]
    local item = row_of(page, M.menu_row)
    local step = dir == "right" and 1 or dir == "left" and -1 or nil
    if dir == "up" or dir == "down" then
        M.menu_row = (M.menu_row - 1 + (dir == "up" and -1 or 1)) % rows_of(page) + 1
    elseif step and item.list then
        M[item.at] = ((M[item.at] or 1) - 1 + step) % #item.list + 1
        M[item.note], M.stage_ask = nil, nil
    elseif step and item.step then
        M.cfg[item[2]] = math.max(item.min, math.min(item.max, M.cfg[item[2]] + step * item.step))
        save()
    elseif dir == "left" then M.menu_in = false
    end
    if a and item.act then
        local ok, e = pcall(M[item.act])
        if not ok then M.enemy_err, M[item.note or "enemy_note"] = tostring(e), "falhou" end
    elseif a and item.button then
        M.cfg[item[2]] = true
        save()
    elseif a and not item.step then
        M.cfg[item[2]] = not M.cfg[item[2]]
        save()
    end
    if b then M.menu_in = false end
end

-- Colours are 0xAABBGGRR. Station navy and hull white, Delphi orange for the choice, signal cyan for what is on,
-- caution yellow around the developer areas.
local C = { panel = 0xF424180E, rail = 0xFF1B1009, line = 0xFF3D2C1F, row = 0xFF45301D, white = 0xFFF2EEE9,
    muted = 0xFFB09A88, orange = 0xFF2A70F0, cyan = 0xFFF0C649, off = 0xFF58463A, caution = 0xFF3DB3F2, ink = 0xFF120A06 }
local UPSCALER = { [0] = "desligado", [1] = "DLSS", [2] = "DLAA", [3] = "FSR 1", [5] = "FSR 3" }

local function paint(dl, ox, oy, w, h, u)
    local V = Vector2f.new
    local function box(x, y, bw, bh, col, round) dl:add_rect_filled(V(ox + x, oy + y), V(ox + x + bw, oy + y + bh), col, round or 0, 0) end
    local function text(x, y, col, s, scale)
        imgui.push_font_size(math.floor(u * (scale or 1)))
        dl:add_text(V(ox + x, oy + y), col, s)
        imgui.pop_font_size()
    end
    local function width(s, scale)
        imgui.push_font_size(math.floor(u * (scale or 1)))
        local n = imgui.calc_text_size(s).x
        imgui.pop_font_size()
        return n
    end
    local function hazard(x, y, bw, bh)                    -- the caution stripes of the station's doors
        box(x, y, bw, bh, C.caution)
        dl:push_clip_rect(V(ox + x, oy + y), V(ox + x + bw, oy + y + bh), true)
        for sx = x - bh, x + bw, bh * 2 do
            dl:add_quad_filled(V(ox + sx, oy + y + bh), V(ox + sx + bh, oy + y), V(ox + sx + bh * 2, oy + y), V(ox + sx + bh, oy + y + bh), C.ink)
        end
        dl:pop_clip_rect()
    end

    local page, railw = PAGES[M.menu_page or 1], u * 12.5
    box(0, 0, w, h, C.panel, u * 0.7)
    box(0, 0, railw, h, C.rail, u * 0.7)
    box(0, 0, w, u * 0.22, C.orange)
    -- title: the two part triangle of the station's company
    dl:add_triangle_filled(V(ox + u * 0.9, oy + u * 2.15), V(ox + u * 2.0, oy + u * 1.0), V(ox + u * 2.0, oy + u * 2.15), C.orange)
    dl:add_triangle_filled(V(ox + u * 2.15, oy + u * 1.0), V(ox + u * 3.2, oy + u * 2.15), V(ox + u * 2.15, oy + u * 2.15), C.white)
    text(u * 3.8, u * 0.85, C.white, "Pragmata VR", 1.3)

    local y, in_dev = u * 3.3, false
    for i, p in ipairs(PAGES) do
        if p.dev and not in_dev then
            in_dev = true
            y = y + u * 0.5
            hazard(u * 0.6, y, railw - u * 1.2, u * 0.35)
            text(u * 0.9, y + u * 0.6, C.caution, "Desenvolvimento")
            y = y + u * 2.0
        end
        local chosen = i == (M.menu_page or 1)
        if chosen then
            box(u * 0.5, y, railw - u, u * 1.42, M.menu_in and C.row or C.orange, u * 0.3)
            if M.menu_in then box(u * 0.5, y, u * 0.25, u * 1.42, C.orange) end
        end
        text(u * (p.dev and 1.5 or 1.1), y + u * 0.2, chosen and C.white or C.muted, p[1])
        y = y + u * 1.5
    end

    local left, right = railw + u * 1.4, w - u * 1.4
    if page.dev then hazard(railw, u * 0.22, w - railw, u * 0.3) end
    text(left, u * 1.0, C.white, page[1], 1.5)
    text(left, u * 2.75, page.dev and C.caution or C.muted, page[2], 0.9)
    box(left, u * 4.1, right - left, 2, C.line)

    local ry = u * 4.5
    for i = 1, rows_of(page) do
        local it = row_of(page, i)
        local chosen = M.menu_in and i == M.menu_row
        if chosen then
            box(left - u * 0.5, ry, right - left + u, u * 1.55, C.row, u * 0.3)
            box(left - u * 0.5, ry, u * 0.25, u * 1.55, C.orange)
        end
        local ty = ry + u * 0.27
        text(left + u * 0.2, ty, C.white, it[1])
        if it.list then
            local s = "<  " .. it.list[M[it.at] or 1][2] .. "  >"
            text(right - width(s, 0.9), ry + u * 0.33, C.cyan, s, 0.9)
        elseif it.act or it.button then
            local s = it.act == "toggle_compare" and M.compare and "Desligar" or "Apertar A"
            local bw = width(s, 0.9) + u * 1.2
            box(right - bw, ry + u * 0.18, bw, u * 1.2, chosen and C.orange or C.off, u * 0.6)
            text(right - bw + u * 0.6, ry + u * 0.33, C.white, s, 0.9)
        elseif it.step then
            local v = M.cfg[it[2]]
            local s = string.format("%g", math.floor(v * 100 + 0.5) / 100)
            local bw, vx = u * 8, right - u * 2.6
            local f = math.max(0, math.min(1, (v - it.min) / (it.max - it.min)))
            box(vx - bw, ry + u * 0.63, bw, u * 0.3, C.off, u * 0.15)
            box(vx - bw, ry + u * 0.63, bw * f, u * 0.3, C.cyan, u * 0.15)
            dl:add_circle_filled(V(ox + vx - bw + bw * f, oy + ry + u * 0.78), u * (chosen and 0.45 or 0.32), C.white, 20)
            text(right - width(s), ty, C.cyan, s)
        else
            local on = M.cfg[it[2]] == true
            local pw, px = u * 2.4, right - u * 2.4
            box(px, ry + u * 0.2, pw, u * 1.15, on and C.cyan or C.off, u * 0.575)
            dl:add_circle_filled(V(ox + px + (on and pw - u * 0.575 or u * 0.575), oy + ry + u * 0.775), u * 0.42, on and C.ink or C.muted, 20)
            local s = on and "Ligado" or "Desligado"
            text(px - width(s, 0.85) - u * 0.6, ry + u * 0.36, on and C.cyan or C.muted, s, 0.85)
        end
        ry = ry + u * 1.62
    end

    if page.info then
        local up = sdk.find_type_definition("via.render.UpscalingInterface")
        local m = up and up:get_method("getUpscalingAlgorithm")
        local alg = m and m:call(nil)
        ry = ry + u
        box(left, ry, right - left, u * 3.6, C.rail, u * 0.4)
        text(left + u * 0.8, ry + u * 0.4, C.muted, "Imagem desenhada por olho", 0.9)
        text(left + u * 0.8, ry + u * 1.55, C.white, tostring(M.res or "?"), 1.4)
        text(left + u * 13, ry + u * 0.4, C.muted, "Upscaling (muda no menu do jogo)", 0.9)
        text(left + u * 13, ry + u * 1.55, C.white, UPSCALER[alg or 0] or "?", 1.4)
    end

    local fy = h - u * 3.6
    box(left, fy, right - left, 2, C.line)
    local it = M.menu_in and row_of(page, M.menu_row)
    local note = it and it.note and M[it.note]
    if note then text(left, fy + u * 0.45, C.orange, tostring(note), 0.95)
    elseif it then text(left, fy + u * 0.45, C.white, it[3] or "", 0.95)
    else text(left, fy + u * 0.45, C.white, "Empurre para a direita ou aperte A para entrar.", 0.95) end
    text(left, fy + u * 2.0, C.muted, M.menu_in and "Analógico: escolher e mudar.   A: ligar ou acionar.   B: voltar.   Gatilhos: outra área."
        or "Analógico: escolher a área.   A: entrar.   B: fechar.", 0.8)
end

function M.menu_draw()
    -- Only our rebuilt REFramework has set_ui_in_headset; with the original one the menu shows on the monitor.
    if vrmod then pcall(function() vrmod:set_ui_in_headset(M.menu_open == true) end) end
    if not M.menu_open then M.menu_in = false return end
    -- ImGui only draws inside get_display_size() (it can stay at the desktop size). Our rebuilt DLL puts the
    -- middle of that area straight ahead; the older one maps the whole eye, so there the menu sits at the bottom.
    local d = imgui.get_display_size()
    local centered = pcall(function() return vrmod:ui_centered() end)
    local u = math.max(16, math.floor(math.min(d.y / 39, d.x / 50)))
    local w, h = u * 44, u * 28
    imgui.set_next_window_pos(Vector2f.new(d.x * 0.5, centered and d.y * 0.5 or d.y), 1, Vector2f.new(0.5, centered and 0.5 or 1))
    imgui.set_next_window_size(Vector2f.new(w, h), 1)
    imgui.push_font_size(u)
    imgui.begin_window("Pragmata VR", nil, 1 + 2 + 4 + 8 + 128 + 256)
    local at = imgui.get_window_pos()
    local dl = imgui.get_window_draw_list()
    dl:push_clip_rect(Vector2f.new(at.x, at.y), Vector2f.new(at.x + w, at.y + h), false)
    local ok, e = pcall(paint, dl, at.x, at.y, w, h, u)
    dl:pop_clip_rect()
    imgui.end_window()
    imgui.pop_font_size()
    if not ok then error(e) end
end

function M.ui()
    if not imgui.tree_node("Pragmata VR") then return end
    local ch, any = false, false
    local function tgl(l, k) ch, M.cfg[k] = imgui.checkbox(l, M.cfg[k]); any = any or ch end
    local function sld(l, k, a, b) ch, M.cfg[k] = imgui.slider_float(l, M.cfg[k], a, b); any = any or ch end
    imgui.text("Estado: " .. tostring(M.reason) .. (M.err and (" | ERRO " .. M.err) or ""))
    tgl("Primeira pessoa", "enabled")
    tgl("Vida infinita", "god")
    tgl("Controles do Quest", "quest")
    tgl("Mao direita e arma no controle", "gun_hand")
    tgl("Mao esquerda no controle", "left_hand")
    tgl("Alvo do hack segue a arma", "hack_aim")
    sld("Arma: inclinacao", "gun_pitch", 0, 110)
    sld("Coice das armas", "gun_kick", 0, 2)
    sld("Peso das armas", "gun_weight", 0, 3)
    sld("Arma: lado", "gun_x", -0.15, 0.15)
    sld("Arma: altura", "gun_y", -0.15, 0.15)
    sld("Arma: frente", "gun_z", -0.2, 0.2)
    tgl("Horizonte nivelado", "level")
    tgl("Sem tranco do recuo na camera", "no_recoil")
    tgl("So as maos (esconder corpo e bracos)", "only_hands")
    tgl("Personagem de frente para o olhar", "face_view")
    tgl("Esconder a Diana", "hide_partner")
    tgl("Esconder a cabeca", "hide_head")
    sld("Altura", "up", -0.3, 0.4)
    sld("Para frente", "forward", -0.2, 0.4)
    sld("Forca do 3D (0 = mono)", "depth3d", 0, 1)
    sld("Suavizar passos", "smooth", 0, 0.6)
    tgl("Hacking na mao esquerda", "hack")
    sld("Hacking: tamanho", "hack_size", 0.15, 1.0)
    sld("Hacking: lado", "hack_right", -0.5, 0.5)
    sld("Hacking: altura", "hack_up", -0.3, 0.6)
    sld("Hacking: distancia", "hack_fwd", 0.0, 0.7)
    tgl("HUD perto", "hud")
    sld("HUD: distancia", "hud_dist", 0.6, 10)
    sld("HUD: tamanho", "hud_size", 0.4, 1.3)
    tgl("Mira no ponto do tiro", "reticle")
    tgl("Telas em C++", "native")
    tgl("Maos e armas em C++", "native_hands")
    tgl("Camera e mira em C++", "native_body")
    tgl("Controle em C++", "native_pad")
    tgl("Extras em C++", "native_extra")
    tgl("Hack em C++", "native_hack")
    sld("Mira: tamanho", "reticle_size", 0.2, 1.5)
    if imgui.button("Recentralizar (F9)") then M.recenter() end
    if any then json.dump_file(CFG_FILE, M.cfg) end
    imgui.tree_pop()
end

if not M.registered_menu then
    M.registered_menu = true
    re.on_frame(function()
        local ok, e = pcall(PVR.menu_draw)
        if not ok then PVR.menu_err = tostring(e) end
    end)
end
if not M.registered then
    M.registered = true
    re.on_pre_application_entry("LockScene", function()
        local ok, e = pcall(PVR.update)
        if not ok then PVR.err = tostring(e); PVR.reason = "error" end
    end)
    re.on_application_entry("UpdateConstraintsEnd", function()
        local ok, e = pcall(PVR.beam)
        if not ok then PVR.beam_err = tostring(e) end
    end)
    re.on_draw_ui(function() PVR.ui() end)
    re.on_script_reset(function() PVR.pick = nil; pcall(PVR.pick_show); PVR.tip_at = nil; pcall(PVR.finger_dot); pcall(deactivate, "reset"); pcall(PVR.hack_pace, false); pcall(PVR.room_close); pcall(PVR.load_box_close); pcall(PVR.restore_ui2120); pcall(PVR.restore_fades); pcall(PVR.restore_far_shadows); pcall(PVR.restore_dead_fx); pcall(PVR.restore_vol_occl); pcall(PVR.restore_cpu_affinity) end)
    local td = sdk.find_type_definition("app.PlayerCameraController")
    local m = td and td:get_method("requestRecoil(app.CameraRecoilParam, System.Single)")
    if m then sdk.hook(m, function() if PVR.recoil() then return sdk.PreHookResult.SKIP_ORIGINAL end end, function(r) return r end) end
end
if not M.glove_hooked2 then
    M.glove_hooked2 = true
    re.on_pre_application_entry("LockScene", function()
        local ok, e = pcall(PVR.pose_glove)
        if not ok then PVR.fade_err = tostring(e) end
    end)
end
-- Infinite ammunition: a weapon of the player's does not spend the bullet (and is filled up, if it was half empty).
function M.free_bullet(w)
    if not M.cfg.ammo then return false end
    local tr = player_transform()
    local owner = tr and w:get_field("_OwnerGameObject")
    if not owner or owner ~= tr:call("get_GameObject") then return false end
    local max = w:get_field("_MaxRemainBulletNum")
    if max and max > 0 then w:set_field("_CurrentRemainingBulletNum", max) end
    M.ammo_n = (M.ammo_n or 0) + 1
    return true
end
-- The laser and the LNA cannon spend their charge without "using a bullet": the weapon in the hand is kept full.
function M.top_up()
    if not M.cfg.ammo or not M.gun or not M.gun.go then return end
    local w = M.gun.go:call("getComponent(System.Type)", sdk.typeof("app.Weapon"))
    if w then M.free_bullet(w) end
end
if not M.registered_ammo then
    M.registered_ammo = true
    local function keep(a)
        local ok, free = pcall(function() return PVR.free_bullet(sdk.to_managed_object(a[2])) end)
        if not ok then PVR.ammo_err = tostring(free)
        elseif free then return sdk.PreHookResult.SKIP_ORIGINAL end
    end
    sdk.hook(sdk.find_type_definition("app.Weapon"):get_method("useBullet"), keep, function(r) return r end)
    local drones = sdk.find_type_definition("app.Wp7600")
    local m = drones and drones:get_method("useBulletForChild")
    if m then sdk.hook(m, keep, function(r) return r end) end
end
if not M.registered_drone then
    M.registered_drone = true
    sdk.hook(sdk.find_type_definition("app.weapon.Wp7600Child"):get_method("onLateUpdate"), function(a)
        thread.get_hook_storage().this = sdk.to_managed_object(a[2])
    end, function(r)
        local ok, e = pcall(PVR.drone_front, thread.get_hook_storage().this)
        if not ok then PVR.drone_err = tostring(e) end
        return r
    end)
end
if not M.registered_drone_back then
    M.registered_drone_back = true
    sdk.hook(sdk.find_type_definition("app.weapon.Wp7600Child"):get_method("onUpdate"), function(a)
        local ok, e = pcall(function() PVR.drone_back(sdk.to_managed_object(a[2])) end)
        if not ok then PVR.drone_err = tostring(e) end
    end, function(r) return r end)
end
if not M.registered_hold then
    M.registered_hold = true
    sdk.hook(sdk.find_type_definition("app.PlayerItemControlDriver"):get_method("updateWeapon"), function(a)
        local ok, e = pcall(function() PVR.hold_weapon(sdk.to_managed_object(a[2])) end)
        if not ok then PVR.hold_err = tostring(e) end
    end, function(r) return r end)
end
-- Each weapon vibrates its own way: how strong (0..1) and for how long (s). The first 60 ms are the blow; after it the
-- hand follows the loudness of the shot as the PC plays it (pvn.sound_level, low notes), or a plain fall when that can't
-- be read. The pulse is sent again every frame: REFramework's OpenXR ignores "start later", so it can't be scheduled.
do
    local BUZZ = {
        wp7900 = { 0.55, 0.12 }, wp20000 = { 0.55, 0.12 },      -- Arma de Punho, DS: a short snap
        wp7000 = { 0.45, 0.09 },                                -- Carabina de Pulsao: one tick per pulse
        wp10100 = { 1.0, 0.60 },                                -- Onda: the biggest blast, dies away slowly
        wp7700 = { 1.0, 0.35 },                                 -- Estilhacador: a shotgun
        wp8000 = { 0.9, 0.18 },                                 -- Britadeira
        wp8100 = { 0.3, 0.15 },                                 -- Laser: a light hum
        wp8200 = { 0.75, 0.35 }, wp7600 = { 0.4, 0.18 }, wp7800 = { 0.6, 0.30 }, wp8300 = { 0.6, 0.22 },
        wp8500 = { 0.45, 0.20 }, wp8600 = { 0.4, 0.20 }, wp8700 = { 0.55, 0.30 }, wp8900 = { 0.5, 0.20 },
        wp9000 = { 0.85, 0.55 },                                -- Misseis: the launch
        wp9100 = { 1.0, 4.8 },                                  -- Canhao de LNA: until its side arms have closed again
    }
    local OTHER = { 0.6, 0.18 }

    -- The LNA cannon's side arms swing open after the shot and close some 4 s later.
    local function arms_moving()
        local g = M.gun and M.gun.go
        local j = g and g:call("get_Transform"):call("getJointByName", "L_PadArm_00_03")
        if not j then return false end
        local q, v, was = j:call("get_LocalRotation"), j:call("get_LocalPosition"), M.arm_was
        M.arm_was = { q.x, q.y, q.z, q.w, v.x, v.y, v.z }
        if not was then return false end
        return math.abs(q.x - was[1]) + math.abs(q.y - was[2]) + math.abs(q.z - was[3]) + math.abs(q.w - was[4])
            + 20 * (math.abs(v.x - was[5]) + math.abs(v.y - was[6]) + math.abs(v.z - was[7])) > 0.002
    end

    local function level()
        if _G.pvn and pvn.sound_level then return pvn.sound_level() end
        return 0
    end

    function M.buzz_start(name)
        local b = BUZZ[name] or OTHER
        local base = level()                                    -- what was already playing
        M.buzz = { t = os.clock(), amp = b[1], len = b[2], base = base, peak = base, name = name }
        M.buzz_n = (M.buzz_n or 0) + 1
        M.buzz_step()
    end

    function M.buzz_step()
        local b = M.buzz
        if not b or not vrmod then return end
        local t, k = os.clock() - b.t, math.min(1, M.cfg.gun_kick)
        if t > b.len or k <= 0 then M.buzz = nil; return end
        local now = level()
        b.peak = math.max(b.peak, now)
        local a = 1
        if t >= 0.06 then
            a = math.exp(-(t - 0.06) / (b.len * 0.45))          -- the plain fall
            if b.peak > b.base * 1.5 + 0.004 then               -- the shot is heard: its own shape
                a = 0.3 * a + 0.7 * math.max(0, (now - b.base) / (b.peak - b.base))
                a = a * math.min(1, (b.len - t) / (b.len * 0.3))
            end
        end
        if b.name == "wp9100" and t >= 0.06 then            -- a heavy hum all the while, hard when the arms move
            a = math.max(0.3, 0.8 * math.exp(-(t - 0.06) / 0.4))
            if arms_moving() then b.moved = os.clock() end
            if b.moved and os.clock() - b.moved < 0.15 then a = math.max(a, 0.75) end
            a = a * math.min(1, (b.len - t) / 0.5)
        end
        a = a * b.amp * k
        if a < 0.03 then return end
        local freq = t < 0.06 and 90 or 45
        vrmod:trigger_haptic_vibration(0, 0.04, freq, a, vrmod:get_right_joystick())
        if (M.two_hands or 0) > 0.3 then vrmod:trigger_haptic_vibration(0, 0.04, freq, a * 0.7, vrmod:get_left_joystick()) end
    end
end

-- A shot (or, for the drill, a strike) of one of the player's weapons: its vibration, and the kick of those that don't
-- ask for their bullet the way the others do (wave gun, LNA cannon).
function M.wave_shot(w)
    local tr = player_transform()
    if not M.active or not tr or w:get_field("_OwnerGameObject") ~= tr:call("get_GameObject") then return end
    local name = w:call("get_GameObject"):call("get_Name")
    local now = os.clock()
    if M.buzz and M.buzz.name == name then
        if now - M.buzz.t < 0.02 then return end            -- the same shot, seen by two hooks
        if name == "wp8100" then M.buzz.t = now - 0.06; return end   -- the laser calls every frame: one long hum
    end
    if name == "wp10100" or name == "wp9100" then
        M.wave_t, M.wave_n = now, (M.wave_n or 0) + 1
        M.kick_shot()
    end
    M.buzz_start(name)
end
if _G.pvn and pvn.sound_level then pvn.sound_level() end    -- start listening before the first shot
if not M.shot_hooks then
    M.shot_hooks = {}
end
do
    -- The shot of every weapon, also of those that have their own; the drill strikes instead of shooting.
    local list = { { "app.Weapon", "shot" }, { "app.Wp8000", "startAttack" } }
    for _, t in ipairs({ "Wp7000", "Wp7500", "Wp7600", "Wp7700", "Wp7800", "Wp7900", "Wp8000", "Wp8100", "Wp8200",
        "Wp8300", "Wp8500", "Wp8600", "Wp8700", "Wp8900", "Wp9000", "Wp9100" }) do
        list[#list + 1] = { "app." .. t, "shot" }
    end
    for _, e in ipairs(list) do
        local key = e[1] .. "." .. e[2]
        local d = not M.shot_hooks[key] and sdk.find_type_definition(e[1])
        for _, m in ipairs(d and d:get_methods() or {}) do
            if m:get_name() == e[2] then                    -- only the class's own method, not an inherited one
                M.shot_hooks[key] = true
                if key == "app.Weapon.shot" and M.registered_wave then break end     -- hooked by the version before
                sdk.hook(m, function(a)
                    local ok, err = pcall(function() PVR.wave_shot(sdk.to_managed_object(a[2])) end)
                    if not ok then PVR.wave_err = tostring(err) end
                end, function(r) return r end)
                break
            end
        end
    end
    M.registered_wave = true
end
if not M.registered_shell then
    M.registered_shell = true
    sdk.hook(sdk.find_type_definition("app.Weapon"):get_method("shot"), function(a)
        PVR.shot_first = nil
        pcall(function() PVR.in_shot = PVR.gun ~= nil and sdk.to_managed_object(a[2]):call("get_GameObject") == PVR.gun.go end)
    end, function(r) PVR.in_shot = false; return r end)
    sdk.hook(sdk.find_type_definition("app.ShellManager"):get_method("requestActivateShell"), function(a)
        local ok, e = pcall(function() PVR.on_shell(sdk.to_managed_object(a[4])) end)
        if not ok then PVR.shell_err = tostring(e) end
    end, function(r) return r end)
end
if not M.registered_hack then
    M.registered_hack = true
    for _, m in ipairs(sdk.find_type_definition("app.HackingManager"):get_methods()) do
        local n = m:get_name()
        if n == "createHackingFrustum" and m:get_num_params() == 4 then
            sdk.hook(m, function() end, function(r)
                local ok, e = pcall(function() PVR.hack_frustum(r) end)
                if not ok then PVR.hack_err = tostring(e) end
                return r
            end)
        elseif n == "getUnitViewPoint" then
            -- Large return value: argument 1 is the hidden result buffer or the thread context, so find the unit by type.
            sdk.hook(m, function(a)
                local st = thread.get_hook_storage()
                st.pos = nil
                for i = 4, 5 do
                    local ok, o = pcall(sdk.to_managed_object, a[i])
                    if ok and o and o:get_type_definition():get_full_name() == "app.PuzzleUnit" then st.pos = o:call("get_Position"); break end
                end
            end, function(r)
                local ok, e = pcall(function() PVR.hack_point(r, thread.get_hook_storage().pos) end)
                if not ok then PVR.hack_err = tostring(e) end
                return r
            end)
        end
    end
end
if not M.registered_search then
    M.registered_search = true
    sdk.hook(sdk.find_type_definition("app.HackingManager"):get_method("getPuzzleInteractableUnitWithPriority"), function()
        local ok, e = pcall(function() PVR.hack_search_begin() end)
        if not ok then PVR.hack_err = tostring(e) end
    end, function(r)
        pcall(function() PVR.hack_search_end() end)
        return r
    end)
end
if not M.registered_plug then
    M.registered_plug = true
    sdk.hook(sdk.find_type_definition("app.hid.KeyAssign"):get_method("update"), function(a)
        local ok, e = pcall(function() PVR.plug_pad(sdk.to_managed_object(a[3])) end)
        if not ok then PVR.pad_err = tostring(e) end
    end, function(r) return r end)
end
if not M.registered_face then
    M.registered_face = true
    re.on_pre_application_entry("UpdateHID", function() pcall(function() PVR.unface() end) end)
    re.on_script_reset(function() pcall(function() PVR.unface() end) end)
end
if vrmod then pcall(function() vrmod:set_handle_pause(false) end) end   -- forget presses from before the mod
if not M.registered_arm then
    M.registered_arm = true
    re.on_application_entry("LateUpdateBehavior", function() pcall(PVR.early_gun) end)
end
if not M.registered_pad then
    M.registered_pad = true
    re.on_application_entry("UpdateHID", function()
        local ok, e = pcall(PVR.update_pad)
        if not ok then PVR.pad_err = tostring(e) end
    end)
end
if not M.registered_eye then
    M.registered_eye = true
    re.on_pre_application_entry("BeginRendering", function()
        local ok, e = pcall(PVR.eye_begin)
        if not ok then PVR.eye_err = tostring(e) end
    end)
    re.on_application_entry("EndRendering", function()
        local ok, e = pcall(PVR.eye_end)
        if not ok then PVR.eye_err = tostring(e) end
    end)
end
if not M.registered_cross then
    M.registered_cross = true
    local cross
    sdk.hook(sdk.find_type_definition("app.gui.ui2070"):get_method("lateUpdateInternal"),
        function(args) cross = sdk.to_managed_object(args[2]) end,
        function(ret)
            local ok, e = pcall(PVR.pick_paint, cross)
            if not ok then PVR.paint_err = tostring(e) end
            return ret
        end)
end
if not M.registered_move then
    M.registered_move = true
    local driver
    sdk.hook(sdk.find_type_definition("app.PlayerMoveDriver"):get_method("updateMoveDamper"),
        function(args) driver = sdk.to_managed_object(args[2]) end,
        function(ret)
            local ok, e = pcall(PVR.linear_move, driver)
            if not ok then PVR.linear_err = tostring(e) end
            return ret
        end)
end
if not M.registered_gui then
    M.registered_gui = true
    if _G.pvn and pvn.gui_snapshot then
        re.on_application_entry("BeginRendering", function()
            local ok, e = pcall(function()
                local hmd = vrmod ~= nil and vrmod:is_hmd_active()
                local ex, ey, ez = 0, 0, 0
                if hmd then
                    local t = vrmod:get_current_eye_transform(false)[3]
                    ex, ey, ez = t.x, t.y, t.z
                end
                pvn.gui_snapshot(M, ex, ey, ez, hmd)
            end)
            if not ok then PVR.gui_snap_err = tostring(e) end
        end)
    end
    if not (_G.pvn and pvn.gui_hook) then
        re.on_pre_gui_draw_element(function(el, ctx)
            local ok, e = pcall(PVR.gui, el)
            if not ok then PVR.gui_err = tostring(e) end
            return true
        end)
    end
end
if not M.registered_ray then
    M.registered_ray = true
    -- Diagnostic: remembers where the game's last real bullet ray went.
    local m = sdk.find_type_definition("app.Weapon"):get_method("castRayForBullet")
    sdk.hook(m, function(args)
        pcall(function()
            local a, b = sdk.to_valuetype(args[2], "via.vec3"), sdk.to_valuetype(args[3], "via.vec3")
            PVR.shot = { ax = a.x, ay = a.y, az = a.z, bx = b.x, by = b.y, bz = b.z, aim = PVR.aim, pose = PVR.pose, n = (PVR.shot and PVR.shot.n or 0) + 1 }
        end)
    end, function(r) return r end)
end
