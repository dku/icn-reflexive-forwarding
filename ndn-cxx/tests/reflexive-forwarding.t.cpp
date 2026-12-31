/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Copyright (c) 2025,  Dirk Kutscher.
 *
 * This file is part of ndn-cxx library (NDN C++ library with eXperimental eXtensions).
 *
 * ndn-cxx library is free software: you can redistribute it and/or modify it under the
 * terms of the GNU Lesser General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later version.
 *
 * ndn-cxx library is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE.  See the GNU Lesser General Public License for more details.
 *
 * You should have received copies of the GNU General Public License and GNU Lesser
 * General Public License along with ndn-cxx, e.g., in COPYING.md file.  If not, see
 * <http://www.gnu.org/licenses/>.
 *
 * See AUTHORS.md for complete list of ndn-cxx authors and contributors.
 */

#include "ndn-cxx/reflexive-forwarding.hpp"
#include "ndn-cxx/lp/nack-header.hpp"

#include "tests/boost-test.hpp"

#include <cstring>

namespace ndn::tests {

using ndn::name::Component;

BOOST_AUTO_TEST_SUITE(TestReflexiveForwarding)

BOOST_AUTO_TEST_CASE(NameComponentType)
{
  const uint8_t value[] = {0x01, 0x02, 0x03};
  Component comp(tlv::ReflexiveNameComponent, value);
  BOOST_CHECK(comp.isReflexive());
  BOOST_CHECK_EQUAL(comp.type(), tlv::ReflexiveNameComponent);
  BOOST_CHECK_EQUAL(comp.type(), 59);
  BOOST_CHECK_EQUAL(comp.value_size(), sizeof(value));
  BOOST_CHECK_EQUAL(comp.toUri(name::UriFormat::CANONICAL), "59=%01%02%03");

  // Round trip through wire encoding
  Block wire = comp.wireEncode();
  BOOST_CHECK_EQUAL(wire.type(), tlv::ReflexiveNameComponent);
  Component decoded(wire);
  BOOST_CHECK(decoded.isReflexive());
  BOOST_CHECK_EQUAL_COLLECTIONS(decoded.value_begin(), decoded.value_end(),
                                comp.value_begin(), comp.value_end());

  // A generic component is not reflexive
  BOOST_CHECK(!Component("hello").isReflexive());
}

BOOST_AUTO_TEST_CASE(NameWithOneReflexiveComponentWire)
{
  // Name = 0x07 0x04 0x3B 0x02 0x01 0x02
  const Name name(Block("0704 3B02 0102"_block));
  BOOST_CHECK(reflexive::isReflexiveName(name));
  const Block wire = name.wireEncode();
  const uint8_t expected[] = {0x07, 0x04, 0x3B, 0x02, 0x01, 0x02};
  BOOST_CHECK_EQUAL(wire.size(), sizeof(expected));
  BOOST_CHECK_EQUAL_COLLECTIONS(wire.begin(), wire.end(),
                                expected, expected + sizeof(expected));
}

BOOST_AUTO_TEST_CASE(ReflexiveAndTriggerName)
{
  const std::vector<uint8_t> rnp{0xDE, 0xAD, 0xBE, 0xEF};
  Name riName;
  riName.append(tlv::ReflexiveNameComponent, span<const uint8_t>(rnp));
  riName.append("object");

  BOOST_CHECK(reflexive::isReflexiveName(riName));
  BOOST_CHECK(!reflexive::isTriggerName(riName));
  auto prefix = reflexive::getReflexiveNamePrefix(riName);
  BOOST_REQUIRE(prefix.has_value());
  BOOST_CHECK(prefix->isReflexive());
  BOOST_CHECK_EQUAL_COLLECTIONS(prefix->value_begin(), prefix->value_end(),
                                rnp.begin(), rnp.end());

  // Trigger Name: RNP as trailing component
  Name tiName("/demo/service");
  tiName.append(tlv::ReflexiveNameComponent, span<const uint8_t>(rnp));
  BOOST_CHECK(!reflexive::isReflexiveName(tiName));
  BOOST_CHECK(reflexive::isTriggerName(tiName));
  prefix = reflexive::getReflexiveNamePrefix(tiName);
  BOOST_REQUIRE(prefix.has_value());
  BOOST_CHECK_EQUAL_COLLECTIONS(prefix->value_begin(), prefix->value_end(),
                                rnp.begin(), rnp.end());

  // Ordinary names carry no RNP
  BOOST_CHECK(!reflexive::getReflexiveNamePrefix(Name("/a/b/c")).has_value());
}

BOOST_AUTO_TEST_CASE(InterestHelpers)
{
  const std::vector<uint8_t> rnp{0x00, 0x11, 0x22, 0x33};

  // Trigger Interest
  Interest ti("/demo/service");
  reflexive::appendReflexiveNamePrefix(ti, rnp);
  BOOST_CHECK(reflexive::isTriggerInterest(ti));
  BOOST_CHECK(!reflexive::isReflexiveInterest(ti));
  BOOST_CHECK_EQUAL(ti.getName()[-1].type(), tlv::ReflexiveNameComponent);

  // Trigger Interest survives a wire round trip
  Block tiWire = ti.wireEncode();
  Interest ti2(tiWire);
  BOOST_CHECK(reflexive::isTriggerInterest(ti2));
  auto tiPrefix = reflexive::getReflexiveNamePrefix(ti2);
  BOOST_REQUIRE(tiPrefix.has_value());
  BOOST_CHECK_EQUAL_COLLECTIONS(tiPrefix->value_begin(), tiPrefix->value_end(),
                                rnp.begin(), rnp.end());

  // Reflexive Interest: RNP as leading component
  Component rnpComp(tlv::ReflexiveNameComponent, rnp);
  Interest ri = reflexive::makeReflexiveInterest(rnpComp, Name("/object/0"));
  BOOST_CHECK(reflexive::isReflexiveInterest(ri));
  BOOST_CHECK(!reflexive::isTriggerInterest(ri));
  BOOST_CHECK_EQUAL(ri.getName()[0].type(), tlv::ReflexiveNameComponent);
  BOOST_CHECK_EQUAL(ri.getName()[-1].type(), tlv::GenericNameComponent);

  Block riWire = ri.wireEncode();
  Interest ri2(riWire);
  BOOST_CHECK(reflexive::isReflexiveInterest(ri2));
  auto riPrefix = reflexive::getReflexiveNamePrefix(ri2);
  BOOST_REQUIRE(riPrefix.has_value());
  BOOST_CHECK_EQUAL_COLLECTIONS(riPrefix->value_begin(), riPrefix->value_end(),
                                rnp.begin(), rnp.end());
}

BOOST_AUTO_TEST_CASE(GenerateReflexiveNamePrefix)
{
  auto rnp1 = reflexive::generateReflexiveNamePrefix();
  auto rnp2 = reflexive::generateReflexiveNamePrefix();
  BOOST_CHECK_EQUAL(rnp1.size(), reflexive::DEFAULT_REFLEXIVE_NAME_PREFIX_LENGTH);
  BOOST_CHECK_EQUAL(rnp2.size(), reflexive::DEFAULT_REFLEXIVE_NAME_PREFIX_LENGTH);
  BOOST_CHECK(rnp1 != rnp2);

  auto rnp3 = reflexive::generateReflexiveNamePrefix(32);
  BOOST_CHECK_EQUAL(rnp3.size(), 32);
}

BOOST_AUTO_TEST_CASE(NackReasonProhibited)
{
  using lp::NackHeader;
  using lp::NackReason;

  NackHeader header;
  header.setReason(NackReason::PROHIBITED);
  BOOST_CHECK_EQUAL(header.getReason(), NackReason::PROHIBITED);

  const Block wire = header.wireEncode();
  BOOST_CHECK_EQUAL(wire.type(), lp::tlv::Nack);

  NackHeader decoded(wire);
  BOOST_CHECK_EQUAL(decoded.getReason(), NackReason::PROHIBITED);

  // The reason is not confused with the standard reasons
  NackHeader noRoute;
  noRoute.setReason(NackReason::NO_ROUTE);
  BOOST_CHECK_EQUAL(noRoute.getReason(), NackReason::NO_ROUTE);
  BOOST_CHECK(NackHeader(noRoute.wireEncode()).getReason() == NackReason::NO_ROUTE);
}

BOOST_AUTO_TEST_SUITE_END() // TestReflexiveForwarding

} // namespace ndn::tests
