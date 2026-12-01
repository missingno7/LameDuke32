#pragma once

namespace lameduke
{
void G_RegisterDemoCommands();
void G_DemoNewGame();
void G_DemoEnteredLevel();
void G_DemoBeforeTick();
void G_DemoAfterTick();
void G_DemoEndLevel();

unsigned G_LoadAttractDemo(unsigned slot);
int runHeadlessReplay(int argc, const char *const *argv);

void closedemowrite(void);
}
