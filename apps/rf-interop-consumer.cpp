/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Reflexive Forwarding interop test (ndn-cxx consumer, ndnd/Go producer):
 * the Trigger Interest travels over NFD -> ndnd -> Go producer; the producer's
 * Reflexive Interest returns via the template paths of both forwarders.
 */

#include <ndn-cxx/face.hpp>
#include <ndn-cxx/reflexive-forwarding.hpp>
#include <ndn-cxx/security/key-chain.hpp>
#include <ndn-cxx/security/signing-helpers.hpp>
#include <ndn-cxx/transport/unix-transport.hpp>
#include <ndn-cxx/util/time.hpp>

#include <iostream>

namespace ndn {

static void
printLine(const std::string& text)
{
  std::cout << text << std::endl;
}

class InteropConsumer
{
public:
  InteropConsumer(Face& face, const std::string& producerPrefix)
    : m_face(face)
    , m_producerPrefix(producerPrefix)
  {
  }

  void
  run()
  {
    m_rnp = reflexive::generateReflexiveNamePrefix();
    m_rnpComponent = name::Component(tlv::ReflexiveNameComponent, m_rnp);
    Name rnpName = Name().append(tlv::ReflexiveNameComponent, m_rnp);
    m_handle = m_face.setInterestFilter(rnpName,
      [this] (const InterestFilter&, const Interest& ri) { onReflexiveInterest(ri); },
      [this] (const Name&) { this->sendTrigger(); },
      [] (const Name&, const std::string& reason) {
        printLine("CONSUMER-FILTER-FAILED reason=" + reason);
      });
  }

private:
  void
  onReflexiveInterest(const Interest& ri)
  {
    printLine("GOT-RI " + ri.getName().toUri());
    Data rd(ri.getName());
    rd.setFreshnessPeriod(0_ms);
    const std::string content = "RD-CONTENT";
    rd.setContent(make_span(reinterpret_cast<const uint8_t*>(content.data()), content.size()));
    m_keyChain.sign(rd, signingWithSha256());
    m_face.put(rd);
    printLine("SENT-RD");
  }

  void
  sendTrigger()
  {
    Interest ti(m_producerPrefix);
    ti.setInterestLifetime(6000_ms);
    reflexive::appendReflexiveNamePrefix(ti, m_rnp);
    printLine("SENT-TI " + ti.getName().toUri());
    m_face.expressInterest(ti,
      [this] (const Interest&, const Data& td) {
        std::string content(reinterpret_cast<const char*>(td.getContent().value()),
                            td.getContent().value_size());
        printLine("GOT-TD content=" + content);
        if (content == "TD-OK") {
          printLine("INTEROP-OK");
        }
        else {
          printLine("INTEROP-FAIL content-mismatch");
        }
        m_face.shutdown();
      },
      [] (const Interest&, const lp::Nack& nack) {
        printLine("TI-NACKED reason=" + std::to_string(static_cast<int>(nack.getReason())));
      },
      [] (const Interest&) { printLine("TI-TIMEOUT"); });
  }

private:
  Face& m_face;
  std::string m_producerPrefix;
  KeyChain m_keyChain;
  RegisteredPrefixHandle m_handle;
  std::vector<uint8_t> m_rnp;
  name::Component m_rnpComponent;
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
    ndn::InteropConsumer consumer(face, prefix);
    consumer.run();
    face.processEvents(ndn::time::milliseconds(15000));
  }
  catch (const std::exception& e) {
    std::cerr << "ERROR: " << e.what() << std::endl;
    return 1;
  }
  return 0;
}
