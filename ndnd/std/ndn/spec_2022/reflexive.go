package spec_2022

import (
	"crypto/rand"

	enc "github.com/named-data/ndnd/std/encoding"
)

// Reflexive Forwarding helpers for NDN
// (draft-irtf-icnrg-reflexive-forwarding).
//
// Wire profile (approach 1 of the draft Section 4.3.1):
//   - Reflexive Interests carry the Reflexive Name Prefix (RNP) as their
//     leading ReflexiveNameComponent (TLV type 59, experimental).
//   - Trigger Interests carry the RNP as their trailing ReflexiveNameComponent.

// DefaultReflexivePrefixLength is the default RNP length in octets
// (128 bits, per RFC 9562).
const DefaultReflexivePrefixLength = 16

// GenerateReflexivePrefix returns a fresh random RNP value.
func GenerateReflexivePrefix() ([]byte, error) {
	value := make([]byte, DefaultReflexivePrefixLength)
	if _, err := rand.Read(value); err != nil {
		return nil, err
	}
	return value, nil
}

// MakeReflexivePrefixComponent wraps an RNP value in a ReflexiveNameComponent.
func MakeReflexivePrefixComponent(rnp []byte) enc.Component {
	return enc.Component{
		Typ: enc.TypeReflexiveNameComponent,
		Val: rnp,
	}
}

// IsReflexiveInterest reports whether the Interest is a Reflexive Interest,
// i.e. its Name starts with a ReflexiveNameComponent.
func (i *Interest) IsReflexiveInterest() bool {
	return i != nil && i.NameV.IsReflexive()
}

// IsTriggerInterest reports whether the Interest carries a Reflexive Name
// Prefix as its trailing name component.
func (i *Interest) IsTriggerInterest() bool {
	if i == nil {
		return false
	}
	_, ok := i.NameV.TriggerReflexivePrefix()
	return ok
}

// ReflexiveNamePrefix returns the RNP component of a Trigger or Reflexive
// Interest: the leading component of a Reflexive Interest, otherwise the
// trailing component of a Trigger Interest.
func (i *Interest) ReflexiveNamePrefix() (enc.Component, bool) {
	if i == nil {
		return enc.Component{}, false
	}
	if prefix, ok := i.NameV.ReflexivePrefix(); ok {
		return prefix, true
	}
	return i.NameV.TriggerReflexivePrefix()
}

// MakeTriggerInterest creates a Trigger Interest for name, carrying rnp as the
// trailing ReflexiveNameComponent.
func MakeTriggerInterest(name enc.Name, rnp []byte) *Interest {
	return &Interest{
		NameV: name.AppendReflexiveComponent(rnp),
	}
}

// MakeReflexiveInterest creates a Reflexive Interest from an RNP component and
// an optional suffix naming the object(s) to fetch from the consumer.
func MakeReflexiveInterest(rnp enc.Component, suffix enc.Name) *Interest {
	name := enc.Name{rnp}
	return &Interest{
		NameV: name.Append(suffix...),
	}
}
