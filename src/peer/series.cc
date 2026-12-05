#include "series.h"

#include "mdp/stats.h"
#include "verdicts.h"

#include <cstdint>

namespace peer {

void series_recorder::take(uint64_t progress, const mdp::stats& st)
{
    sample s = now(progress);
    s.pending_transmissions = st.gauges.pending_transmissions;
    s.delivery_queue_length = st.gauges.delivery_queue_length;
    s.incomplete_messages = st.gauges.incomplete_messages;
    s.reassembly_bytes = st.gauges.reassembly_bytes;
    s.pending_confirmations = st.gauges.pending_confirmations;
    s.peers = st.peers.size();
    push(s);
}

} // namespace peer
