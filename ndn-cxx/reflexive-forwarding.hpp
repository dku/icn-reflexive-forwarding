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
 */

#ifndef NDN_CXX_REFLEXIVE_FORWARDING_HPP
#define NDN_CXX_REFLEXIVE_FORWARDING_HPP

#include "ndn-cxx/interest.hpp"
#include "ndn-cxx/util/random.hpp"

#include <cstdint>
#include <optional>
#include <vector>

/**
 * @brief Helpers for Reflexive Forwarding for CCNx and NDN Protocols
 *        (draft-irtf-icnrg-reflexive-forwarding).
 */
namespace ndn::reflexive {

/**
 * @brief Default length of a Reflexive Name Prefix (RNP) in octets.
 *
 * The draft recommends a 128-bit random value; see RFC 9562 (UUID).
 */
inline constexpr size_t DEFAULT_REFLEXIVE_NAME_PREFIX_LENGTH = 16;

/**
 * @brief Generate a fresh Reflexive Name Prefix (RNP) value.
 * @param length Number of random octets; 16 (128 bits) by default.
 * @throw std::runtime_error if the random number generator fails.
 *
 * The consumer assigns this value and SHOULD use a fresh random value for
 * each Trigger Interest (draft Section 4.3).
 */
inline std::vector<uint8_t>
generateReflexiveNamePrefix(size_t length = DEFAULT_REFLEXIVE_NAME_PREFIX_LENGTH)
{
  std::vector<uint8_t> value(length);
  random::generateSecureBytes(value);
  return value;
}

/**
 * @brief Check whether a Name is a Reflexive Name, i.e. its first (highest-order)
 *        component is a ReflexiveNameComponent.
 * @sa draft-irtf-icnrg-reflexive-forwarding Section 4.3
 */
inline bool
isReflexiveName(const Name& name)
{
  return !name.empty() && name[0].isReflexive();
}

/**
 * @brief Check whether a Name is a Trigger Name, i.e. it carries a
 *        ReflexiveNameComponent as its last (trailing) component.
 *
 * This is approach 1 of the draft Section 4.3.1: the Reflexive Name Prefix is
 * represented as a Reflexive Name Segment appended to the Trigger Interest name.
 */
inline bool
isTriggerName(const Name& name)
{
  return !name.empty() && name[-1].isReflexive();
}

/**
 * @brief Extract the Reflexive Name Prefix (RNP) from a Name.
 *
 * If the Name starts with a ReflexiveNameComponent (Reflexive Name), that
 * leading component is returned. Otherwise, if it ends with one (Trigger
 * Name), the trailing component is returned. Otherwise nullopt.
 */
inline std::optional<name::Component>
getReflexiveNamePrefix(const Name& name)
{
  if (isReflexiveName(name)) {
    return name[0];
  }
  if (isTriggerName(name)) {
    return name[-1];
  }
  return std::nullopt;
}

/**
 * @brief Check whether an Interest is a Reflexive Interest.
 */
inline bool
isReflexiveInterest(const Interest& interest)
{
  return isReflexiveName(interest.getName());
}

/**
 * @brief Check whether an Interest is a Trigger Interest (carries an RNP).
 */
inline bool
isTriggerInterest(const Interest& interest)
{
  return isTriggerName(interest.getName());
}

/**
 * @brief Extract the Reflexive Name Prefix (RNP) from an Interest.
 */
inline std::optional<name::Component>
getReflexiveNamePrefix(const Interest& interest)
{
  return getReflexiveNamePrefix(interest.getName());
}

/**
 * @brief Append a Reflexive Name Prefix to an Interest, making it a
 *        Trigger Interest.
 * @param interest the Interest to modify; its Name is extended with a
 *                 ReflexiveNameComponent carrying @p rnp as value.
 * @param rnp the Reflexive Name Prefix value assigned by the consumer.
 */
inline Interest&
appendReflexiveNamePrefix(Interest& interest, span<const uint8_t> rnp)
{
  Name name = interest.getName();
  name.append(tlv::ReflexiveNameComponent, rnp);
  interest.setName(std::move(name));
  return interest;
}

/**
 * @brief Create a Reflexive Interest from an RNP and an optional suffix.
 * @param rnp the Reflexive Name Prefix (a ReflexiveNameComponent).
 * @param suffix name components to append to the RNP, naming the object(s)
 *               the producer wants to fetch from the consumer.
 *
 * The resulting Interest name starts with the Reflexive Name Segment, as
 * required by the draft Section 4.3.
 */
inline Interest
makeReflexiveInterest(const name::Component& rnp, const PartialName& suffix = {})
{
  Name name;
  name.append(rnp);
  name.append(suffix);
  return Interest(name);
}

} // namespace ndn::reflexive

#endif // NDN_CXX_REFLEXIVE_FORWARDING_HPP
