#pragma once

namespace traceview {

// What a control widget's command means, so the backend knows which ones may
// be merged, skipped or refused when the link is busy, and which must arrive
// (Backend::sendControlCommand()).
enum class ControlCommandKind {
    // A button press. Refused, not kept for later, when it cannot go out now:
    // a press acting seconds afterwards would be a surprise.
    Press,
    // The press command again while the button is held. Skipped while the
    // previous command of the same button has no answer yet.
    Repeat,
    // The button was let go: the "stop" of a held command. Never dropped, and
    // ahead of everything else that waits.
    Release,
    // A switch position, or the value a slider was left at. Kept until it can
    // go out; a newer one from the same control replaces it.
    State,
    // A value on the way while a slider moves. One unanswered at a time, only
    // the latest kept.
    Value,
    // The slider stopped at the last Value sent: if that one still waits, it
    // now counts as State. Never sent by itself.
    ValueSettled,
};

}  // namespace traceview
