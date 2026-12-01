#pragma once

namespace lameduke
{
int parseContentOption(int argc, const char *const *argv, int &i);
bool initializeContent(const char *assets, const char *userdir = nullptr);
void setWorldViewAspect();
int runFrontend(int argc, const char *const *argv);
int runHeadlessReplay(int argc, const char *const *argv);
int runMapViewer(int argc, const char *const *argv);
}
