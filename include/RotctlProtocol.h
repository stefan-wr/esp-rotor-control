#ifndef ROTCTLPROTOCOL_H
#define ROTCTLPROTOCOL_H

#include <string>

// Hamlib rotctld protocol parser
// ******************************
// Parses command lines as rotctld does and formats its responses, including
// the extended response protocol ('+' or a separator character before the
// command). The rotor itself is reached through the Backend interface, so
// this part has no hardware dependencies.
namespace RotctlProtocol {

    // Hamlib error codes, sent negated as "RPRT -<code>"
    enum Error : int {
        RIG_OK = 0,
        RIG_EINVAL = 1,     // Invalid parameter
        RIG_ENIMPL = 4,     // Function not implemented
        RIG_EPROTO = 8,     // Protocol error
        RIG_ENAVAIL = 11,   // Function not available
        RIG_ELIMIT = 21,    // Limit exceeded
        RIG_EACCESS = 22    // Access denied
    };

    // Hamlib rot_move() directions
    enum Move : int {
        ROT_MOVE_UP = 1 << 1,
        ROT_MOVE_DOWN = 1 << 2,
        ROT_MOVE_LEFT = 1 << 3,         // CCW
        ROT_MOVE_RIGHT = 1 << 4,        // CW
        ROT_MOVE_UP_LEFT = 1 << 5,
        ROT_MOVE_UP_RIGHT = 1 << 6,
        ROT_MOVE_DOWN_LEFT = 1 << 7,
        ROT_MOVE_DOWN_RIGHT = 1 << 8
    };

    // Hamlib rot_status_t flags
    enum Status : unsigned {
        ROT_STATUS_BUSY = 1 << 0,
        ROT_STATUS_MOVING = 1 << 1,
        ROT_STATUS_MOVING_AZ = 1 << 2,
        ROT_STATUS_MOVING_LEFT = 1 << 3,
        ROT_STATUS_MOVING_RIGHT = 1 << 4
    };

    const int ROT_SPEED_NOCHANGE = -1;
    const int ROTCTLD_PROT_VER = 1;

    // Rotor access used by the parser. Methods return RIG_OK or a positive error code.
    class Backend {
    public:
        virtual ~Backend() {}
        virtual float getAzimuth() = 0;
        virtual int setPosition(float az, float el) = 0;
        virtual int stop() = 0;
        virtual int park() = 0;
        virtual int move(int direction, int speed) = 0;
        virtual int reset(int reset) = 0;
        virtual unsigned getStatus() = 0;
        virtual std::string getInfo() = 0;
        virtual float minAz() = 0;
        virtual float maxAz() = 0;
        virtual int model() = 0;
    };

    // => Process one received line (without line end), append the response to out.
    // Returns false if the client asked to close the connection.
    bool processLine(const std::string &line, Backend &backend, std::string &out);
}

#endif //ROTCTLPROTOCOL_H
