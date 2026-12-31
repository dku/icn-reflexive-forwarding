// Reflexive Forwarding end-to-end test for ndnd: consumer side.
package main

import (
	"fmt"
	"math/rand"
	"os"
	"time"

	enc "github.com/named-data/ndnd/std/encoding"
	"github.com/named-data/ndnd/std/engine"
	"github.com/named-data/ndnd/std/ndn"
	spec "github.com/named-data/ndnd/std/ndn/spec_2022"
	sig "github.com/named-data/ndnd/std/security/signer"
	"github.com/named-data/ndnd/std/types/optional"
)

func printLine(text string) {
	fmt.Println(text)
}

func makeInterest(app ndn.Engine, name enc.Name, lifetime time.Duration) *ndn.EncodedInterest {
	cfg := &ndn.InterestConfig{
		Lifetime: optional.Some(lifetime),
		Nonce:    optional.Some(rand.Uint32()),
	}
	interest, err := app.Spec().MakeInterest(name, cfg, nil, nil)
	if err != nil {
		printLine("MAKE-INTEREST-FAILED " + err.Error())
		os.Exit(1)
	}
	return interest
}

func replyData(app ndn.Engine, name enc.Name, content string, reply ndn.WireReplyFunc) {
	data, err := app.Spec().MakeData(name, &ndn.DataConfig{
		ContentType: optional.Some(ndn.ContentTypeBlob),
	}, enc.Wire{[]byte(content)}, sig.NewSha256Signer())
	if err != nil {
		printLine("MAKE-DATA-FAILED " + err.Error())
		return
	}
	if err := reply(data.Wire); err != nil {
		printLine("REPLY-FAILED " + err.Error())
		return
	}
	printLine("SENT-RD " + name.String())
}

func main() {
	sock := "/tmp/ndn-reflexive/ndnd.sock"
	if len(os.Args) > 1 {
		sock = os.Args[1]
	}

	app := engine.NewBasicEngine(engine.NewUnixFace(sock))
	if err := app.Start(); err != nil {
		printLine("CONSUMER-START-FAILED " + err.Error())
		os.Exit(1)
	}

	prefix, _ := enc.NameFromStr("/demo/rf")
	rnp, err := spec.GenerateReflexivePrefix()
	if err != nil {
		printLine("RNP-FAILED " + err.Error())
		os.Exit(1)
	}
	rnpComp := spec.MakeReflexivePrefixComponent(rnp)
	rnpName := enc.Name{rnpComp}

	done := make(chan struct{})
	var result string

	handleRI := func(args ndn.InterestHandlerArgs) {
		printLine("GOT-RI " + args.Interest.Name().String())
		replyData(app, args.Interest.Name(), "RD-CONTENT", args.Reply)
	}

	if err := app.RegisterRoute(rnpName); err != nil {
		printLine("CONSUMER-REGISTER-FAILED " + err.Error())
		os.Exit(1)
	}
	if err := app.AttachHandler(rnpName, handleRI); err != nil {
		printLine("CONSUMER-ATTACH-FAILED " + err.Error())
		os.Exit(1)
	}

	// Phase 1: Trigger Interest
	tiName := prefix.AppendReflexiveComponent(rnp)
	printLine("SENT-TI " + tiName.String())
	app.Express(makeInterest(app, tiName, 4*time.Second), func(res ndn.ExpressCallbackArgs) {
		if res.Result != ndn.InterestResultData {
			printLine(fmt.Sprintf("TI-NO-DATA result=%d", res.Result))
			result = "FAIL"
			close(done)
			return
		}
		content := string(res.Data.Content().Join())
		printLine("GOT-TD " + content)
		if content != "TD-OK" {
			result = "FAIL"
			close(done)
			return
		}

		// Phase 2: verify the forwarder did not cache the Reflexive Data.
		// Remove the local handler and route so that only the forwarder can
		// answer the probe; ndnd has no Nacks, so the probe just times out.
		app.DetachHandler(rnpName)
		app.UnregisterRoute(rnpName)
		probeName := enc.Name{rnpComp}
		argSuffix, _ := enc.NameFromStr("/arg/1")
		probeName = probeName.Append(argSuffix...)
		app.Express(makeInterest(app, probeName, 800*time.Millisecond), func(res ndn.ExpressCallbackArgs) {
			if res.Result == ndn.InterestResultData {
				printLine("RD-WAS-CACHED-FAIL")
				result = "FAIL"
				close(done)
				return
			}
			printLine("RD-NOT-CACHED")
			// Re-register to answer the producer's follow-up Reflexive Interest.
			app.AttachHandler(rnpName, handleRI)
			app.RegisterRoute(rnpName)
			result = "PASS"
			close(done)
		})
	})

	<-done
	if result == "PASS" {
		printLine("ALL-CHECKS-PASSED")
	} else {
		printLine("SOME-CHECKS-FAILED")
		os.Exit(1)
	}
	time.Sleep(3 * time.Second) // let the follow-up exchange finish
}
