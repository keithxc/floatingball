#ifndef RADIALFAN_LAYOUT_P_H
#define RADIALFAN_LAYOUT_P_H

#include <QString>

// Shared compact labels for the root notification ring and drilled child rings.
namespace RadialFanLayout {
QString shortLabel(QString text, int maxLen = 7);
}

#endif // RADIALFAN_LAYOUT_P_H
