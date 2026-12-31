(ns rf-producer
  "Reflexive Forwarding interop producer (NDN-RF/1): an icn-clj producer on a
  UDP socket behind a patched NDNd forwarder, exchanging with the Go
  reference consumer (this repository (apps/rfconsumer).

  Usage:  clojure -M:rf-producer [bind-port]

  The interop script registers the producer with the forwarder:
    ndnd fw route-add prefix=/demo/rf face=udp4://127.0.0.1:<port>

  Prints the same milestones as the Go rfproducer: PRODUCER-READY, GOT-TI,
  GOT-RD, SENT-TD, SENT-FOLLOWUP-RI, GOT-RD-FOLLOWUP. The follow-up
  Reflexive Interest (sent 3s after the Trigger Data, when the template is
  already gone) travels the normal FIB path and is answered by the consumer
  only if the forwarder did not keep stale template state."
  (:require [icn-clj.name :as name]
            [icn-clj.face.udp :as udp]
            [icn-clj.reflexive :as rf])
  (:gen-class))

(defn print-line [s]
  (println s)
  (flush))

(defn -main [& args]
  (let [port (Long/parseLong (or (first args) "16368"))
        sock (udp/open port)]
    (print-line "PRODUCER-READY")
    (rf/rf-serve!
     {:socket sock}
     {:prefix (name/from-uri "/demo/rf")
      :suffix (name/from-uri "/arg/1")
      :suffix-2 (name/from-uri "/arg/2")
      :follow-up-delay-ms 3000
      :td (fn [_ _] "TD-OK")
      :on-rd (fn [rd-name _ follow-up?]
               (if follow-up?
                 (print-line (str "GOT-RD-FOLLOWUP " (rf/uri rd-name)))
                 (print-line (str "GOT-RD " (rf/uri rd-name)))))
      :log (fn [msg]
             (when (or (.startsWith msg "GOT-TI")
                       (.startsWith msg "SENT-TD")
                       (= msg "SENT-FOLLOWUP-RI"))
               (print-line msg)))
      :timeout-ms 2000})))
