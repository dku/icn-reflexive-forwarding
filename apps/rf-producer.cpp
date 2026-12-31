/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Reflexive Forwarding end-to-end test: producer side.
 *
 * Receives Trigger Interests under /demo/rf, issues Reflexive Interests
 * back to the consumer using the RNP carried in the Trigger Interest,
 * and answers the Trigger Interest with Trigger Data once the Reflexive
 * Data has been fetched.
 *
 * After answering the Trigger Interest, a follow-up Reflexive Interest is
 * sent for a different suffix: it must be processed as a normal Interest
 * (the template was removed with the Trigger Data).
 */

#include <ndn-cxx/face.hpp>
#include <ndn-cxx/reflexive-forwarding.hpp>
#include <ndn-cxx/security/key-chain.hpp>
#include <ndn-cxx/security/signing-helpers.hpp>
#include <ndn-cxx/transport/unix-transport.hpp>
#include <ndn-cxx/util/scheduler.hpp>
#include <ndn-cxx/util/time.hpp>

#include <iostream>

namespace ndn {

static void
printLine(const std::string& text)
{
  std::cout << text << std::endl;
}

class RfProducer
{
public:
  RfProducer(Face& face, const std::string& prefix)
    : m_face(face)
    , m_scheduler(face.getIoContext())
  {
    m_prefixHandle = m_face.setInterestFilter(Name(prefix),
      [this] (const InterestFilter&, const Interest& ti) { onTriggerInterest(ti); },
      [prefix] (const Name&) { printLine("PRODUCER-READY prefix=" + prefix); },
      [] (const Name&, const std::string& reason) {
        printLine("PRODUCER-FILTER-FAILED reason=" + reason);
      });
  }

private:
  void
  answerTrigger(const Interest& ti)
  {
    Data td(ti.getName());
    td.setFreshnessPeriod(0_ms);
    const std::string content = "TD-OK";
    td.setContent(make_span(reinterpret_cast<const uint8_t*>(content.data()), content.size()));
    m_keyChain.sign(td, signingWithSha256());
    m_face.put(td);
    printLine("SENT-TD name=" + td.getName().toUri());
  }

  void
  sendReflexive(const name::Component& rnp, const std::string& suffix,
                const DataCallback& onRd,
                const NackCallback& onNack,
                const TimeoutCallback& onTimeout)
  {
    Interest ri = reflexive::makeReflexiveInterest(rnp, Name(suffix));
    ri.setInterestLifetime(2000_ms);
    m_face.expressInterest(ri, onRd, onNack, onTimeout);
  }

  void
  onTriggerInterest(const Interest& ti)
  {
    auto rnp = reflexive::getReflexiveNamePrefix(ti);
    if (!rnp) {
      printLine("GOT-TI-NO-RNP name=" + ti.getName().toUri());
      return;
    }
    printLine("GOT-TI name=" + ti.getName().toUri());
    name::Component rnpComponent = *rnp;

    sendReflexive(rnpComponent, "/arg/1",
      // Reflexive Data received: answer the Trigger Interest, then check the
      // post-exchange behavior with a follow-up Reflexive Interest.
      [this, ti, rnpComponent] (const Interest&, const Data& rd) {
        printLine("GOT-RD name=" + rd.getName().toUri());
        this->answerTrigger(ti);
        m_scheduler.schedule(3500_ms, [this, rnpComponent] {
          printLine("SENT-FOLLOWUP-RI");
          this->sendReflexive(rnpComponent, "/arg/2",
            [] (const Interest&, const Data& rd2) {
              printLine("GOT-RD-FOLLOWUP name=" + rd2.getName().toUri());
            },
            [] (const Interest&, const lp::Nack& nack) {
              printLine("FOLLOWUP-NACKED reason=" + std::to_string(static_cast<int>(nack.getReason())));
            },
            [] (const Interest&) { printLine("FOLLOWUP-TIMEOUT"); });
        });
      },
      // The consumer rejected the Reflexive Interest (T_RETURN_PROHIBITED):
      // the forwarder must have removed the template; a follow-up Reflexive
      // Interest is processed as a normal Interest.
      [this, ti, rnpComponent] (const Interest&, const lp::Nack& nack) {
        printLine("GOT-RI-NACK reason=" + std::to_string(static_cast<int>(nack.getReason())));
        if (nack.getReason() == lp::NackReason::PROHIBITED) {
          printLine("PROHIBITED-NACK-RECEIVED");
        }
        m_scheduler.schedule(800_ms, [this, ti, rnpComponent] {
          printLine("SENT-FOLLOWUP-RI");
          this->sendReflexive(rnpComponent, "/arg/2",
            [this, ti] (const Interest&, const Data& rd2) {
              printLine("GOT-RD-FOLLOWUP name=" + rd2.getName().toUri());
              this->answerTrigger(ti);
            },
            [this, ti] (const Interest&, const lp::Nack& nack2) {
              printLine("FOLLOWUP-NACKED reason=" + std::to_string(static_cast<int>(nack2.getReason())));
              this->answerTrigger(ti);
            },
            [this, ti] (const Interest&) {
              printLine("FOLLOWUP-TIMEOUT");
              this->answerTrigger(ti);
            });
        });
      },
      [this, ti] (const Interest&) {
        printLine("RI-TIMEOUT");
        this->answerTrigger(ti);
      });
  }

private:
  Face& m_face;
  KeyChain m_keyChain;
  scheduler::Scheduler m_scheduler;
  RegisteredPrefixHandle m_prefixHandle;
};

} // namespace ndn

int
main(int argc, char** argv)
{
  std::string prefix = "/demo/rf";
  std::string faceUri = "unix:///tmp/ndn-reflexive/nfd.sock";
  if (argc > 1) {
    prefix = argv[1];
  }
  if (argc > 2) {
    faceUri = argv[2];
  }

  try {
    auto transport = ndn::UnixTransport::create(faceUri);
    ndn::Face face(transport);
    ndn::RfProducer producer(face, prefix);
    face.processEvents();
  }
  catch (const std::exception& e) {
    std::cerr << "ERROR: " << e.what() << std::endl;
    return 1;
  }
  return 0;
}
