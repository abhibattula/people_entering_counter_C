#pragma once

typedef struct {
    int  lighting_acceptable;
    int  door_fully_visible;
    char crowding_risk[8];
    char camera_adjustment[8];
} QualityResult;

int quality_assess(unsigned char **bgr_frames,
                   int *widths, int *heights,
                   int n_frames, QualityResult *out);
