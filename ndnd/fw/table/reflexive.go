package table

import (
	enc "github.com/named-data/ndnd/std/encoding"
)

// ReflexiveEntry is a template PIT entry for one Reflexive Name Prefix (RNP)
// (draft-irtf-icnrg-reflexive-forwarding Section 4.2).
//
// It records the PIT entries of the pending Trigger Interests that carried
// the RNP; their incoming faces form the reverse path for Reflexive Interests.
type ReflexiveEntry struct {
	// Triggers are the Trigger Interest PIT entries, in the same forwarding
	// thread as this table.
	Triggers []PitEntry
}

// ReflexiveTable stores template PIT entries keyed by the RNP component.
//
// Warning: All methods must be called in the same forwarding goroutine that
// owns the PIT entries (reflexive names are pinned to forwarding thread 0).
type ReflexiveTable struct {
	entries map[string]*ReflexiveEntry
}

// NewReflexiveTable creates an empty ReflexiveTable.
func NewReflexiveTable() *ReflexiveTable {
	return &ReflexiveTable{
		entries: make(map[string]*ReflexiveEntry),
	}
}

// AddTrigger records a Trigger Interest PIT entry under its RNP.
// Duplicates are ignored.
func (t *ReflexiveTable) AddTrigger(rnp enc.Component, pitEntry PitEntry) {
	key := rnp.TlvStr()
	entry, ok := t.entries[key]
	if !ok {
		entry = &ReflexiveEntry{}
		t.entries[key] = entry
	}
	for _, trigger := range entry.Triggers {
		if trigger == pitEntry {
			return
		}
	}
	entry.Triggers = append(entry.Triggers, pitEntry)
}

// Find returns the template for an RNP, pruning triggers whose PIT entries
// have been erased. Returns nil if no live template exists.
func (t *ReflexiveTable) Find(rnp enc.Component) *ReflexiveEntry {
	key := rnp.TlvStr()
	entry, ok := t.entries[key]
	if !ok {
		return nil
	}

	live := entry.Triggers[:0]
	for _, trigger := range entry.Triggers {
		if trigger.EncName() != nil {
			live = append(live, trigger)
		}
	}
	entry.Triggers = live
	if len(live) == 0 {
		delete(t.entries, key)
		return nil
	}
	return entry
}

// Remove removes a Trigger Interest PIT entry from every template, deleting
// templates that become empty. Called when a Trigger Interest PIT entry is
// satisfied or expires.
func (t *ReflexiveTable) Remove(pitEntry PitEntry) {
	for key, entry := range t.entries {
		live := entry.Triggers[:0]
		for _, trigger := range entry.Triggers {
			if trigger != pitEntry {
				live = append(live, trigger)
			}
		}
		entry.Triggers = live
		if len(live) == 0 {
			delete(t.entries, key)
		}
	}
}

// Erase deletes the template for an RNP entirely
// (T_RETURN_PROHIBITED handling, draft Section 6.1.2).
func (t *ReflexiveTable) Erase(rnp enc.Component) {
	delete(t.entries, rnp.TlvStr())
}

// Size returns the number of templates.
func (t *ReflexiveTable) Size() int {
	return len(t.entries)
}
