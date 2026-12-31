#ifndef H264_SPS_H
#define H264_SPS_H

#include <string>

struct sps_info {
    unsigned width = 0, height = 0;    /* in whole macroblocks */
    unsigned refs = 0, refs_kept = 0;  /* reference frames asked for, and left after fitting */
};

/* Makes a sequence parameter set (NAL unit without start code) fit level 4.2,
 * the most the player's Full HD decoder takes. Encoders that declare a higher
 * level can also ask for more reference frames than 4.2 has room for, and the
 * decoder then stops after the first picture. Pictures over Full HD only get
 * the level. Returns false and leaves nal alone if it can't be read. */
bool sps_fit_full_hd(std::string &nal, sps_info *info = nullptr);

#endif
