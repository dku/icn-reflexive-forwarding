/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Reflexive Forwarding end-to-end test: consumer side.
 *
 * Phase 1 (basic exchange + cache/fallback checks):
 *   - sends a Trigger Interest with RNP1,
 *   - answers the Reflexive Interest with Reflexive Data,
 *   - receives Trigger Data,
 *   - verifies the Reflexive Data was not cached by the forwarder,
 * Phase 2 (T_RETURN_PROHIBITED handling):
 *   - sends a Trigger Interest with RNP2,
 *   - rejects the Reflexive Interest with a PROHIBITED Nack,
 *   - answers a follow-up Reflexive Interest normally.
 */

#include <ndn-cxx/face.hpp>
#include <ndn-cxx/reflexive-forwarding.hpp>
#include <ndn-cxx/security/key-chain.hpp>
#include <ndn-cxx/security/signing-helpers.hpp>
#include <ndn-cxx/transport/unix-transport.hpp>
#include <ndn-cxx/util/scheduler.hpp>
#include <ndn-cxx/util/time.hpp>

#include <iostream>
#include <map>

namespace ndn {

static void
printLine(const std::string& text)
{
  std::cout << text << std::endl;
}

class RfConsumer
{
public:
  RfConsumer(Face& face, const std::string& producerPrefix)
    : m_face(face)
    , m_scheduler(face.getIoContext())
    , m_producerPrefix(producerPrefix)
  {
  }

  void
  run()
  {
    m_rnp1 = reflexive::generateReflexiveNamePrefix();
    m_rnp1Component = name::Component(tlv::ReflexiveNameComponent, m_rnp1);
    Name rnp1Name = Name().append(tlv::ReflexiveNameComponent, m_rnp1);
    m_rnp1Handle = m_face.setInterestFilter(rnp1Name,
      [this] (const InterestFilter&, const Interest& ri) { onReflexiveInterest(1, ri); },
      [this, rnp1Name] (const Name&) {
        printLine("CONSUMER-READY rnp1=" + rnp1Name.toUri());
        this->sendTrigger(1);
      },
      [] (const Name&, const std::string& reason) {
        printLine("CONSUMER-FILTER-FAILED reason=" + reason);
      });
  }

private:
  void
  onReflexiveInterest(int phase, const Interest& ri)
  {
    printLine("GOT-RI name=" + ri.getName().toUri());

    if (phase == 2 && !m_prohibitedSent) {
      // Reject the Reflexive Interest of phase 2 with T_RETURN_PROHIBITED.
      m_prohibitedSent = true;
      lp::Nack nack(ri);
      nack.setReason(lp::NackReason::PROHIBITED);
      m_face.put(nack);
      printLine("SENT-PROHIBITED name=" + ri.getName().toUri());
      return;
    }

    Data rd(ri.getName());
    rd.setFreshnessPeriod(0_ms);
    const std::string content = "RD-CONTENT";
    rd.setContent(make_span(reinterpret_cast<const uint8_t*>(content.data()), content.size()));
    m_keyChain.sign(rd, signingWithSha256());
    m_face.put(rd);
    printLine("SENT-RD name=" + rd.getName().toUri());
  }

  void
  sendTrigger(int phase)
  {
    const auto& rnp = (phase == 1) ? m_rnp1 : m_rnp2;
    Interest ti(m_producerPrefix);
    ti.setInterestLifetime(4000_ms);
    reflexive::appendReflexiveNamePrefix(ti, rnp);
    printLine("SENT-TI name=" + ti.getName().toUri());
    m_face.expressInterest(ti,
      [this, phase] (const Interest&, const Data& td) { onTriggerData(phase, td); },
      [this, phase] (const Interest&, const lp::Nack& nack) {
        printLine("TI-NACKED reason=" + std::to_string(static_cast<int>(nack.getReason())));
      },
      [] (const Interest&) { printLine("TI-TIMEOUT"); });
  }

  void
  onProbeDone()
  {
    printLine("RD-NOT-CACHED");
    m_rdNotCached = true;
    // Re-register the rnp1 filter so that the producer's follow-up Reflexive
    // Interest (sent after the Trigger Data) can be answered normally.
    Name rnp1Name = Name().append(tlv::ReflexiveNameComponent, m_rnp1);
    m_rnp1Handle = m_face.setInterestFilter(rnp1Name,
      [this] (const InterestFilter&, const Interest& ri) { onReflexiveInterest(1, ri); },
      [] (const Name&) {},
      [] (const Name&, const std::string& reason) {
        printLine("CONSUMER-FILTER-REREG-FAILED reason=" + reason);
      });
  }

  void
  onTriggerData(int phase, const Data& td)
  {
    std::string content(reinterpret_cast<const char*>(td.getContent().value()),
                        td.getContent().value_size());
    printLine("GOT-TD phase=" + std::to_string(phase) + " name=" + td.getName().toUri()
              + " content=" + content);

    if (phase == 1) {
      m_gotTd1 = content == "TD-OK";
      // Verify the forwarder did not cache the Reflexive Data. First remove
      // the local filter (and the FIB route) so that the probe Interest is
      // answered only by the forwarder; ndn-cxx dispatches expressed Interests
      // to local filters, which would otherwise answer the probe locally.
      m_rnp1Handle.unregister(
        [this] {
          Interest probe = reflexive::makeReflexiveInterest(m_rnp1Component, Name("/arg/1"));
          probe.setInterestLifetime(800_ms);
          m_face.expressInterest(probe,
            [] (const Interest&, const Data&) {
              printLine("RD-WAS-CACHED-FAIL");
            },
            [this] (const Interest&, const lp::Nack&) { this->onProbeDone(); },
            [this] (const Interest&) { this->onProbeDone(); });
        },
        [] (const std::string& reason) {
          printLine("UNSET-FAILED reason=" + reason);
        });

      // Start phase 2 after the probe concludes.
      m_scheduler.schedule(2_s, [this] {
        m_rnp2 = reflexive::generateReflexiveNamePrefix();
        Name rnp2Name = Name().append(tlv::ReflexiveNameComponent, m_rnp2);
        m_rnp2Handle = m_face.setInterestFilter(rnp2Name,
          [this] (const InterestFilter&, const Interest& ri) { onReflexiveInterest(2, ri); },
          [this] (const Name&) { this->sendTrigger(2); },
          [] (const Name&, const std::string& reason) {
            printLine("CONSUMER-FILTER-2-FAILED reason=" + reason);
          });
      });
    }
    else {
      m_gotTd2 = content == "TD-OK";
      printLine("CONSUMER-DONE");
      if (m_gotTd1 && m_rdNotCached && m_prohibitedSent && m_gotTd2) {
        printLine("ALL-CHECKS-PASSED");
      }
      else {
        printLine("SOME-CHECKS-FAILED td1=" + std::to_string(m_gotTd1)
                  + " rdNotCached=" + std::to_string(m_rdNotCached)
                  + " prohibited=" + std::to_string(m_prohibitedSent)
                  + " td2=" + std::to_string(m_gotTd2));
      }
      m_scheduler.schedule(500_ms, [this] { m_face.shutdown(); });
    }
  }

private:
  Face& m_face;
  std::string m_producerPrefix;
  KeyChain m_keyChain;
  scheduler::Scheduler m_scheduler;
  RegisteredPrefixHandle m_rnp1Handle;
  RegisteredPrefixHandle m_rnp2Handle;

  std::vector<uint8_t> m_rnp1;
  name::Component m_rnp1Component;
  std::vector<uint8_t> m_rnp2;

  bool m_gotTd1 = false;
  bool m_gotTd2 = false;
  bool m_rdNotCached = false;
  bool m_prohibitedSent = false;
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
    ndn::RfConsumer consumer(face, prefix);
    consumer.run();
    face.processEvents(ndn::time::milliseconds(30000));
  }
  catch (const std::exception& e) {
    std::cerr << "ERROR: " << e.what() << std::endl;
    return 1;
  }
  return 0;
}
