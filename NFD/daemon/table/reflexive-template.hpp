/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Copyright (c) 2025,  Dirk Kutscher.
 *
 * This file is part of NFD (Named Data Networking Forwarding Daemon).
 * See AUTHORS.md for complete list of NFD authors and contributors.
 *
 * NFD is free software: you can redistribute it and/or modify it under the terms
 * of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * NFD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
 * PURPOSE.  See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * NFD, e.g., in COPYING.md file.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef NFD_DAEMON_TABLE_REFLEXIVE_TEMPLATE_HPP
#define NFD_DAEMON_TABLE_REFLEXIVE_TEMPLATE_HPP

#include "pit-entry.hpp"

#include <algorithm>
#include <map>
#include <vector>

/**
 * @brief Reflexive forwarding template PIT table.
 *
 * Implements the "template PIT entry" of draft-irtf-icnrg-reflexive-forwarding
 * Section 4.2: for each Trigger Interest carrying a Reflexive Name Prefix
 * (RNP), a template is keyed by the RNP and records the PIT entries of the
 * pending Trigger Interests. When a Reflexive Interest with a matching RNP
 * arrives, the forwarder uses the template to forward it along the incoming
 * face(s) of the Trigger Interest, bypassing the FIB and forwarding strategy.
 *
 * The template entries hold weak references to the Trigger Interest PIT
 * entries: templates never extend the lifetime of a PIT entry, and dead
 * triggers are pruned lazily.
 */
namespace nfd::pit {

class ReflexiveTemplateTable : noncopyable
{
public:
  class Template
  {
  public:
    /**
     * @brief Add a Trigger Interest PIT entry to the template.
     *
     * Duplicates (e.g. an aggregated/retransmitted Trigger Interest) are
     * ignored.
     */
    void
    addTrigger(const shared_ptr<pit::Entry>& pitEntry)
    {
      for (auto& weakTrigger : m_triggers) {
        if (auto existing = weakTrigger.lock(); existing == pitEntry) {
          return;
        }
      }
      m_triggers.emplace_back(pitEntry);
    }

    /**
     * @brief Remove @p pitEntry from the template (no-op if not present).
     */
    void
    removeTrigger(const shared_ptr<pit::Entry>& pitEntry)
    {
      for (auto it = m_triggers.begin(); it != m_triggers.end();) {
        auto current = it->lock();
        if (current == nullptr || current == pitEntry) {
          it = m_triggers.erase(it);
        }
        else {
          ++it;
        }
      }
    }

    /**
     * @brief Return the live Trigger Interest PIT entries.
     *
     * PIT entries that have been erased in the meantime are pruned.
     */
    std::vector<shared_ptr<pit::Entry>>
    getLiveTriggers() const
    {
      std::vector<shared_ptr<pit::Entry>> result;
      for (auto it = m_triggers.begin(); it != m_triggers.end();) {
        auto pitEntry = it->lock();
        if (pitEntry == nullptr) {
          it = m_triggers.erase(it);
        }
        else {
          result.push_back(std::move(pitEntry));
          ++it;
        }
      }
      return result;
    }

    /**
     * @brief Delete the RNP from all Trigger Interest PIT entries and drop the
     *        triggers (T_RETURN_PROHIBITED handling, draft Section 6.1.2).
     */
    void
    clearReflexivePrefixes()
    {
      for (auto& weakTrigger : m_triggers) {
        if (auto pitEntry = weakTrigger.lock()) {
          pitEntry->clearReflexivePrefix();
        }
      }
      m_triggers.clear();
    }

    /**
     * @brief Whether all Trigger Interest PIT entries have disappeared.
     */
    bool
    empty() const
    {
      return std::all_of(m_triggers.begin(), m_triggers.end(),
                         [] (const auto& weakTrigger) { return weakTrigger.expired(); });
    }

  private:
    mutable std::vector<weak_ptr<pit::Entry>> m_triggers;
  };

  /**
   * @brief Record a Trigger Interest PIT entry under its RNP.
   */
  Template&
  addTrigger(const name::Component& rnp, const shared_ptr<pit::Entry>& pitEntry)
  {
    auto& entry = m_table[rnp];
    entry.addTrigger(pitEntry);
    return entry;
  }

  /**
   * @brief Find the template for an RNP.
   * @return nullptr if no template exists or all triggers have expired.
   */
  Template*
  find(const name::Component& rnp)
  {
    auto it = m_table.find(rnp);
    if (it == m_table.end()) {
      return nullptr;
    }
    if (it->second.empty()) {
      m_table.erase(it);
      return nullptr;
    }
    return &it->second;
  }

  /**
   * @brief Remove @p pitEntry from every template it appears in.
   *
   * Called when a Trigger Interest PIT entry is satisfied or expires.
   */
  void
  remove(const shared_ptr<pit::Entry>& pitEntry)
  {
    for (auto it = m_table.begin(); it != m_table.end();) {
      it->second.removeTrigger(pitEntry);
      if (it->second.empty()) {
        it = m_table.erase(it);
      }
      else {
        ++it;
      }
    }
  }

  /**
   * @brief Delete the template for @p rnp entirely (T_RETURN_PROHIBITED).
   */
  void
  erase(Template* entry)
  {
    for (auto it = m_table.begin(); it != m_table.end(); ++it) {
      if (&it->second == entry) {
        it->second.clearReflexivePrefixes();
        m_table.erase(it);
        return;
      }
    }
  }

  size_t
  size() const noexcept
  {
    return m_table.size();
  }

  void
  clear() noexcept
  {
    m_table.clear();
  }

private:
  std::map<name::Component, Template> m_table;
};

} // namespace nfd::pit

#endif // NFD_DAEMON_TABLE_REFLEXIVE_TEMPLATE_HPP
