// Reflexive Forwarding end-to-end test for ndnd: producer side.
package main

import (
	"fmt"
	"math/rand"
	"os"
	"time"

	enc "github.com/named-data/ndnd/std/encoding"
	"github.com/named-data/ndnd/std/engine"
	"github.com/named-data/ndnd/std/ndn"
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

func main() {
	sock := "/tmp/ndn-reflexive/ndnd.sock"
	if len(os.Args) > 1 {
		sock = os.Args[1]
	}

	app := engine.NewBasicEngine(engine.NewUnixFace(sock))
	if err := app.Start(); err != nil {
		printLine("PRODUCER-START-FAILED " + err.Error())
		os.Exit(1)
	}

	prefix, _ := enc.NameFromStr("/demo/rf")
	if err := app.RegisterRoute(prefix); err != nil {
		printLine("PRODUCER-REGISTER-FAILED " + err.Error())
		os.Exit(1)
	}

	sendReflexive := func(rnp enc.Component, suffix string, cb ndn.ExpressCallbackFunc) {
		riName := enc.Name{rnp}
		suffixName, _ := enc.NameFromStr(suffix)
		riName = riName.Append(suffixName...)
		app.Express(makeInterest(app, riName, 2*time.Second), cb)
	}

	answerTrigger := func(tiName enc.Name, reply ndn.WireReplyFunc) {
		data, err := app.Spec().MakeData(tiName, &ndn.DataConfig{
			ContentType: optional.Some(ndn.ContentTypeBlob),
		}, enc.Wire{[]byte("TD-OK")}, sig.NewSha256Signer())
		if err != nil {
			printLine("MAKE-TD-FAILED " + err.Error())
			return
		}
		if err := reply(data.Wire); err != nil {
			printLine("REPLY-TD-FAILED " + err.Error())
			return
		}
		printLine("SENT-TD " + tiName.String())
	}

	err := app.AttachHandler(prefix, func(args ndn.InterestHandlerArgs) {
		tiName := args.Interest.Name()
		rnp, ok := tiName.TriggerReflexivePrefix()
		if !ok {
			printLine("GOT-TI-NO-RNP " + tiName.String())
			return
		}
		printLine("GOT-TI " + tiName.String())

		sendReflexive(rnp, "/arg/1", func(res ndn.ExpressCallbackArgs) {
			if res.Result == ndn.InterestResultData {
				printLine("GOT-RD " + res.Data.Name().String())
				answerTrigger(tiName, args.Reply)
				time.AfterFunc(3500*time.Millisecond, func() {
					printLine("SENT-FOLLOWUP-RI")
					sendReflexive(rnp, "/arg/2", func(res2 ndn.ExpressCallbackArgs) {
						if res2.Result == ndn.InterestResultData {
							printLine("GOT-RD-FOLLOWUP " + res2.Data.Name().String())
						} else {
							printLine(fmt.Sprintf("FOLLOWUP-NO-DATA result=%d", res2.Result))
						}
					})
				})
			} else {
				printLine(fmt.Sprintf("RI-NO-DATA result=%d", res.Result))
			}
		})
	})
	if err != nil {
		printLine("PRODUCER-ATTACH-FAILED " + err.Error())
		os.Exit(1)
	}
	printLine("PRODUCER-READY")

	select {}
}
