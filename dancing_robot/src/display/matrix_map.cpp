#include "display/matrix_map.hpp"

namespace dancing {
namespace {

void rotate(int rotation, int width, int height, int& x, int& y, int& outWidth, int& outHeight) {
    outWidth = width;
    outHeight = height;
    if (rotation == 90) {
        const int nx = y;
        const int ny = width - 1 - x;
        x = nx;
        y = ny;
        outWidth = height;
        outHeight = width;
    } else if (rotation == 180) {
        x = width - 1 - x;
        y = height - 1 - y;
    } else if (rotation == 270) {
        const int nx = height - 1 - y;
        const int ny = x;
        x = nx;
        y = ny;
        outWidth = height;
        outHeight = width;
    }
}

}  // namespace

bool mapLogicalToPhysical(const MatrixConfig& matrix, int logicalIndex, bool compensatePanelRoll,
                          float panelRollRad, int& physicalIndex) {
    const int count = static_cast<int>(matrix.width) * static_cast<int>(matrix.height);
    if (matrix.width == 0 || matrix.height == 0 || logicalIndex < 0 || logicalIndex >= count) {
        return false;
    }
    // Le roulis du panneau n'est pas compensé, même si l'appelant le fournit.
    (void)panelRollRad;
    if (compensatePanelRoll) {
        // Point d'extension explicite. Désactivé : le visage tourne avec J5.
    }

    int x = logicalIndex % matrix.width;
    int y = logicalIndex / matrix.width;
    int width = 0;
    int height = 0;
    rotate(matrix.rotation, matrix.width, matrix.height, x, y, width, height);
    if (matrix.flipHorizontal) {
        x = width - 1 - x;
    }
    if (matrix.flipVertical) {
        y = height - 1 - y;
    }
    if (matrix.serpentine && (y % 2) == 1) {
        x = width - 1 - x;
    }
    physicalIndex = y * width + x;
    return physicalIndex >= 0 && physicalIndex < count;
}

}  // namespace dancing
