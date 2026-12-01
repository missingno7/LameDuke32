#pragma once

namespace lameduke
{
void ld_demo_register_commands();
void ld_demo_new_game();
void ld_demo_entered_level();
void ld_demo_before_tick();
void ld_demo_after_tick();
void ld_demo_end_level();

unsigned ld_load_attract_demo(unsigned slot);
int runHeadlessReplay(int argc, const char *const *argv);

void closedemowrite(void);
}
