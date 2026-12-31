package table

import (
	"testing"

	"github.com/named-data/ndnd/fw/core"
	"github.com/named-data/ndnd/fw/defn"
	enc "github.com/named-data/ndnd/std/encoding"
	"github.com/named-data/ndnd/std/types/optional"
	"github.com/stretchr/testify/assert"
)

func reflexiveInterest(name enc.Name) *defn.FwInterest {
	return &defn.FwInterest{
		NameV:  name,
		NonceV: optional.Some(uint32(1234)),
	}
}

func TestReflexiveTableAddFind(t *testing.T) {
	setReplacementPolicy("lru")
	table := NewReflexiveTable()
	assert.Equal(t, 0, table.Size())

	pitCS := NewPitCS(func(PitEntry) {})
	rnp := enc.Component{Typ: enc.TypeReflexiveNameComponent, Val: []byte{1, 2, 3, 4}}

	// Trigger Interest /demo/rf/<RNC>
	tiName := enc.Name{
		{Typ: enc.TypeGenericNameComponent, Val: []byte("demo")},
		{Typ: enc.TypeGenericNameComponent, Val: []byte("rf")},
		rnp,
	}
	pitEntry, _ := pitCS.InsertInterest(reflexiveInterest(tiName), nil, 42)
	assert.False(t, pitEntry.HasReflexivePrefix())
	pitEntry.SetReflexivePrefix(rnp)
	assert.True(t, pitEntry.HasReflexivePrefix())

	table.AddTrigger(rnp, pitEntry)
	assert.Equal(t, 1, table.Size())

	// Duplicate add is ignored
	table.AddTrigger(rnp, pitEntry)
	entry := table.Find(rnp)
	assert.NotNil(t, entry)
	assert.Len(t, entry.Triggers, 1)

	// Find with a different RNP returns nil
	other := enc.Component{Typ: enc.TypeReflexiveNameComponent, Val: []byte{9, 9, 9, 9}}
	assert.Nil(t, table.Find(other))

	// Remove drops the template
	table.Remove(pitEntry)
	assert.Equal(t, 0, table.Size())
	assert.Nil(t, table.Find(rnp))
}

func TestReflexiveTablePruneDeadTriggers(t *testing.T) {
	setReplacementPolicy("lru")
	table := NewReflexiveTable()
	pitCS := NewPitCS(func(PitEntry) {})
	rnp := enc.Component{Typ: enc.TypeReflexiveNameComponent, Val: []byte{5, 6, 7, 8}}

	tiName := enc.Name{
		{Typ: enc.TypeGenericNameComponent, Val: []byte("demo")},
		rnp,
	}
	pitEntry, _ := pitCS.InsertInterest(reflexiveInterest(tiName), nil, 42)
	table.AddTrigger(rnp, pitEntry)
	assert.Equal(t, 1, table.Size())

	// Erasing the PIT entry makes the trigger dead; Find prunes it.
	assert.True(t, pitCS.RemoveInterest(pitEntry))
	assert.Nil(t, table.Find(rnp))
	assert.Equal(t, 0, table.Size())
}

func TestReflexiveTableErase(t *testing.T) {
	setReplacementPolicy("lru")
	table := NewReflexiveTable()
	pitCS := NewPitCS(func(PitEntry) {})
	rnp := enc.Component{Typ: enc.TypeReflexiveNameComponent, Val: []byte{11, 12}}

	tiName := enc.Name{
		{Typ: enc.TypeGenericNameComponent, Val: []byte("demo")},
		rnp,
	}
	pitEntry, _ := pitCS.InsertInterest(reflexiveInterest(tiName), nil, 42)
	pitEntry.SetReflexivePrefix(rnp)
	table.AddTrigger(rnp, pitEntry)
	assert.Equal(t, 1, table.Size())

	// T_RETURN_PROHIBITED: erase the template and drop the RNP association.
	table.Erase(rnp)
	assert.Equal(t, 0, table.Size())
	pitEntry.ClearReflexivePrefix()
	assert.False(t, pitEntry.HasReflexivePrefix())
}

// Keep the core import referenced (config in other tests).
var _ = core.C
