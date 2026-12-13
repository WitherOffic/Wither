#pragma once
#include "relayupload.h"

namespace RelayUploadHttp {
// The Wither session bearer is used at the API origin only, never on a relay request.
// Calling this does not perform I/O. Construct and use the returned transport within one worker.
RelayUpload::Transport transport(const QByteArray &witherBearer);
RelayUpload::Transport loopbackFixture(const QUrl &api,const QByteArray &syntheticBearer);
}
