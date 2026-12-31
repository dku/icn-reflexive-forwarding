(ns rf-consumer
  "Reflexive Forwarding interop consumer (NDN-RF/1): an icn-clj consumer on a
  UDP face to a patched NDNd forwarder, exchanging with the Go reference
  producer (this repository (apps/rfproducer).

  Usage:  clojure -M:rf-consumer [forwarder-host] [forwarder-port]

  Prints the same milestones as the Go rfconsumer so the interop script
  (interop/rf-interop.sh) can assert the same lines: SENT-TI, GOT-RI,
  SENT-RD, GOT-TD, RD-NOT-CACHED, ALL-CHECKS-PASSED."
  (:require [icn-clj.name :as name]
            [icn-clj.tlv :as tlv]
            [icn-clj.face.udp :as udp]
            [icn-clj.reflexive :as rf])
  (:gen-class))

(defn print-line [s]
  (println s)
  (flush))

(defn -main [& args]
  (let [host (or (first args) "127.0.0.1")
        port (Long/parseLong (or (second args) "16367"))
        sock (udp/open 0)]
    (try
      (let [{:keys [td rd-cached]}
            (rf/rf-fetch!
             {:socket sock :host host :port port}
             {:prefix (name/from-uri "/demo/rf")
              :timeout-ms 4000
              :retx 2
              :probe? true
              :log print-line})]
        (when-not (= "TD-OK" (tlv/utf8-str (:content td)))
          (print-line "TD-CONTENT-MISMATCH")
          (System/exit 1))
        (when rd-cached
          (print-line "RD-WAS-CACHED-FAIL")
          (System/exit 1))
        (print-line "ALL-CHECKS-PASSED")
        (System/exit 0))
      (catch clojure.lang.ExceptionInfo e
        (print-line (str "CONSUMER-FAILED " (.getMessage e)))
        (System/exit 1))
      (finally
        (udp/close! sock)))))
