#pragma once
struct lua_State;
struct REFrameworkPluginInitializeParam_s;

// Leaves the table of native functions on top of the stack and sets it as the global "pvn".
// reframework::API must already be initialized.
void pv_native_register(lua_State* L);
void pv_native_set_plugin(const void* param);
void pv_native_on_lua_destroyed(lua_State* L);
bool pv_native_on_pre_gui_draw_element(void* element, void* context);
void pv_native_restore_affinity();
void pv_native_on_device_reset();           // the game's screen was made again
