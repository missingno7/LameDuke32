#pragma once

namespace lameduke
{
bool initializeContent(const char *assets, const char *userdir = nullptr);
int runHeadlessReplay(int argc, const char *const *argv);
int runMapViewer(int argc, const char *const *argv);
}
