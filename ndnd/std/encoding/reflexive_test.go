package encoding

import (
	"testing"

	"github.com/stretchr/testify/assert"
)

func reflexivePrefix() []byte {
	return []byte{0xDE, 0xAD, 0xBE, 0xEF}
}

func TestReflexiveComponentType(t *testing.T) {
	comp := Component{Typ: TypeReflexiveNameComponent, Val: reflexivePrefix()}
	assert.True(t, comp.IsReflexive())
	assert.Equal(t, TLNum(0x3b), comp.Typ)

	// Round trip through wire encoding
	buf := make([]byte, comp.EncodingLength())
	comp.EncodeInto(buf)
	parsed, err := ComponentFromBytes(buf)
	assert.NoError(t, err)
	assert.True(t, parsed.IsReflexive())
	assert.Equal(t, comp.Val, parsed.Val)

	assert.False(t, Component{Typ: TypeGenericNameComponent, Val: []byte("x")}.IsReflexive())
}

func TestReflexiveNameHelpers(t *testing.T) {
	rnp := reflexivePrefix()

	// Reflexive Name: leading RNC
	riName := Name{
		{Typ: TypeReflexiveNameComponent, Val: rnp},
		{Typ: TypeGenericNameComponent, Val: []byte("arg")},
	}
	assert.True(t, riName.IsReflexive())
	prefix, ok := riName.ReflexivePrefix()
	assert.True(t, ok)
	assert.Equal(t, rnp, prefix.Val)
	_, ok = riName.TriggerReflexivePrefix()
	assert.False(t, ok)

	// Trigger Name: trailing RNC
	tiName := Name{
		{Typ: TypeGenericNameComponent, Val: []byte("demo")},
		{Typ: TypeReflexiveNameComponent, Val: rnp},
	}
	assert.False(t, tiName.IsReflexive())
	_, ok = tiName.ReflexivePrefix()
	assert.False(t, ok)
	prefix, ok = tiName.TriggerReflexivePrefix()
	assert.True(t, ok)
	assert.Equal(t, rnp, prefix.Val)

	// AppendReflexiveComponent
	tn := Name{{Typ: TypeGenericNameComponent, Val: []byte("demo")}}.AppendReflexiveComponent(rnp)
	_, ok = tn.TriggerReflexivePrefix()
	assert.True(t, ok)

	// Ordinary names
	plain, _ := NameFromStr("/a/b/c")
	assert.False(t, plain.IsReflexive())
	_, ok = plain.TriggerReflexivePrefix()
	assert.False(t, ok)
}

func TestReflexiveNameWire(t *testing.T) {
	// Name = 0x07 0x04 0x3B 0x02 0x01 0x02
	name := Name{{Typ: TypeReflexiveNameComponent, Val: []byte{0x01, 0x02}}}
	wire := name.Bytes()
	expected := []byte{0x07, 0x04, 0x3B, 0x02, 0x01, 0x02}
	assert.Equal(t, expected, wire)

	// Round trip
	parsed, err := NameFromBytes(wire)
	assert.NoError(t, err)
	assert.True(t, parsed.IsReflexive())
	assert.Equal(t, []byte{0x01, 0x02}, parsed[0].Val)
}
