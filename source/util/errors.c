#include "util/errors.h"

typedef struct {
    Result res;
    const char* text;
} KnownResult;

static const KnownResult s_known[] = {
    {R_SB_CANCELLED, "The operation was cancelled."},
    {R_SB_HTTP, "The server returned an error. The file may have moved or the server is down."},
    {R_SB_NO_MEMORY, "ShopBrew ran out of memory. Close other screens and try again."},
    {R_SB_BAD_DATA, "The file is damaged or not in the expected format."},
    {R_SB_IO, "Reading or writing the SD card failed. Check that it is inserted and not full."},
    {R_SB_SIZE_MISMATCH, "The download was incomplete (size mismatch). Try again."},
    {R_SB_HASH_MISMATCH, "The download is corrupted (checksum mismatch). Try again."},
    {R_SB_NOT_FOUND, "The file or item could not be found."},
    {R_SB_READ_ONLY, "This location is read-only. Enable Advanced mode in Settings to write to NAND."},
    {R_SB_NETWORK, "Could not reach the server. Check your Wi-Fi connection."},
    {R_SB_UNSUPPORTED, "This kind of file or action is not supported."},
    {R_SB_EXTRACT, "Extracting the archive failed. It may be damaged or use an unsupported format."},
    {R_SB_TLS, "The secure connection failed (certificate or TLS error). Check the 3DS clock is correct, or turn off \"Verify TLS certificates\" in Settings."},
    {R_SB_NO_WIFI, "You are not connected to the internet. Connect to Wi-Fi and try again."},
    {(Result)0xC8E083BC, "Not enough free space to install this title."},
    {(Result)0xD8A083FA, "The title is already installed at a newer version."},
    {(Result)0xC8A083F7, "The title or ticket could not be found."},
    {(Result)0xD8E0806A, "The CIA is not valid for this system, or it is damaged."},
    {(Result)0xC8804478, "The file or folder already exists."},
    {(Result)0xC8804470, "The file or folder already exists."},
    {(Result)0xC8804471, "The file or folder already exists."},
    {(Result)0xC8804464, "The file or folder does not exist."},
    {(Result)0xC8804465, "The file or folder does not exist."},
    {(Result)0xC8804466, "The folder is not empty."},
    {(Result)0xC86044D2, "The SD card is full."},
    {(Result)0xC88044D2, "The storage is full."},
    {(Result)0xD8604664, "The game card was removed."},
    {(Result)0xC8A04555, "No game card is inserted."},
    {(Result)0xE0E046BE, "Access denied. This needs a CIA build or Luma3DS service patches."},
    {(Result)0xD9001BEA, "The secure value or save data does not exist."},
    {(Result)0xC8A12402, "The camera is in use by another application."},
};

static const char* level_text(int level) {
    switch (level) {
        case RL_SUCCESS: return "success";
        case RL_INFO: return "info";
        case RL_FATAL: return "fatal";
        case RL_RESET: return "reset";
        case RL_REINITIALIZE: return "reinitialize";
        case RL_USAGE: return "usage";
        case RL_PERMANENT: return "permanent";
        case RL_TEMPORARY: return "temporary";
        case RL_STATUS: return "status";
        default: return "unknown";
    }
}

static const char* summary_text(int s) {
    switch (s) {
        case RS_SUCCESS: return "Success.";
        case RS_NOP: return "Nothing to do.";
        case RS_WOULDBLOCK: return "The system is busy. Try again.";
        case RS_OUTOFRESOURCE: return "The system ran out of resources (memory, handles or space).";
        case RS_NOTFOUND: return "Something that was needed could not be found.";
        case RS_INVALIDSTATE: return "The system is in the wrong state for this action.";
        case RS_NOTSUPPORTED: return "This action is not supported.";
        case RS_INVALIDARG: return "An invalid value was given. The file may be damaged.";
        case RS_WRONGARG: return "A wrong value was given. The file may be damaged.";
        case RS_CANCELED: return "The operation was cancelled.";
        case RS_STATUSCHANGED: return "Something changed while the operation was running.";
        case RS_INTERNAL: return "An internal system error occurred.";
        default: return "An unknown error occurred.";
    }
}

static const char* module_text(int m) {
    switch (m) {
        case RM_FS: return "FS";
        case RM_AM: return "AM";
        case RM_HTTP: return "HTTP";
        case RM_SOC: return "SOC";
        case RM_SSL: return "SSL";
        case RM_CAM: return "CAM";
        case RM_APPLICATION: return "ShopBrew";
        case RM_APPLET: return "APPLET";
        case RM_NS: return "NS";
        case RM_DSP: return "DSP";
        case RM_GSP: return "GSP";
        case RM_SRV: return "SRV";
        case RM_OS: return "OS";
        case RM_KERNEL: return "KERNEL";
        case RM_CARD: return "CARD";
        case RM_SDMC: return "SDMC";
        default: return "system";
    }
}

const char* result_explain(Result res) {
    for (size_t i = 0; i < ARRAY_LEN(s_known); i++) {
        if (s_known[i].res == res) return s_known[i].text;
    }
    if (R_MODULE(res) == RM_FS && R_DESCRIPTION(res) >= 120 && R_DESCRIPTION(res) < 140)
        return "The file or folder could not be found.";
    if (R_MODULE(res) == RM_SOC || R_MODULE(res) == RM_HTTP)
        return "A network error occurred. Check your Wi-Fi connection.";
    return summary_text(R_SUMMARY(res));
}

void result_format(char* out, size_t n, Result res) {
    snprintf(out, n, "Error 0x%08lX (%s, %s)\n%s", (unsigned long)res, module_text(R_MODULE(res)),
             level_text(R_LEVEL(res)), result_explain(res));
}
