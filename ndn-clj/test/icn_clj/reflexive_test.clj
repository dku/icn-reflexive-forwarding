(ns icn-clj.reflexive-test
  (:require [clojure.test :refer [deftest is testing]]
            [icn-clj.reflexive :as rf]
            [icn-clj.tlv :as tlv]
            [icn-clj.name :as name]
            [icn-clj.packet :as pkt]
            [icn-clj.lp :as lp]
            [icn-clj.face.udp :as udp]
            [icn-clj.face.stream :as stream])
  (:import [java.net ServerSocket]
           [java.security MessageDigest]))

;; ---------------------------------------------------------------------------
;; Wire format (NDN-RF/1): RNC type 59, RI leading, TI trailing
;; ---------------------------------------------------------------------------

(deftest rnp-generation
  (let [rnp (rf/rnp!)]
    (is (= 16 (alength rnp)))
    (is (not (java.util.Arrays/equals rnp (rf/rnp!))))))

(deftest typed-name-encode-parse-roundtrip
  (let [rnp (rf/rnp!)
        encoded (name/encode [(rf/rnc rnp)])]
    ;; the Name TLV's value is the component stream
    (let [{:keys [type value]} (tlv/read-tlv encoded 0)]
      (is (= 7 type))
      (let [[parsed] (name/parse-typed value)]
        (is (rf/rnc? parsed))
        (is (java.util.Arrays/equals rnp (:value parsed)))))))

(deftest trigger-and-reflexive-names
  (let [rnp (rf/rnp!)
        prefix (name/from-uri "/demo/rf")
        suffix (name/from-uri "/arg/1")
        ti-name (rf/trigger-name prefix rnp)
        ri-name (rf/reflexive-name rnp suffix)]
    (testing "trigger name: RNP is the trailing component"
      (is (rf/trigger-name? ti-name))
      (is (not (rf/reflexive-name? ti-name)))
      (is (java.util.Arrays/equals rnp (rf/trailing-rnp ti-name)))
      (is (nil? (rf/leading-rnp ti-name)))
      (is (= prefix (rf/trigger-prefix ti-name))))
    (testing "reflexive name: RNP is the leading component"
      (is (rf/reflexive-name? ri-name))
      (is (not (rf/trigger-name? ri-name)))
      (is (java.util.Arrays/equals rnp (rf/leading-rnp ri-name)))
      (is (nil? (rf/trailing-rnp ri-name)))
      (is (= suffix (rf/reflexive-suffix ri-name))))
    (testing "rnp-of works on both"
      (is (java.util.Arrays/equals rnp (rf/rnp-of ti-name)))
      (is (java.util.Arrays/equals rnp (rf/rnp-of ri-name))))
    (testing "plain names carry no RNP"
      (is (not (rf/trigger-name? prefix)))
      (is (not (rf/reflexive-name? prefix)))
      (is (nil? (rf/rnp-of prefix)))
      (is (nil? (rf/trigger-prefix prefix)))
      (is (nil? (rf/reflexive-suffix prefix)))
      (is (nil? (rf/rnp-of []))))))

(deftest trigger-interest-wire
  (let [rnp (rf/rnp!)
        ti (rf/make-trigger-interest (name/from-uri "/demo/rf") rnp
                                     {:lifetime 1000})
        parsed (pkt/parse-interest ti)]
    (is parsed)
    (is (= "/demo/rf" (name/uri (pop (:name parsed)))))
    (is (= 1000 (:lifetime parsed)))
    (testing "typed view keeps the RNC"
      (let [typed (rf/interest-name-typed ti)]
        (is (rf/trigger-name? typed))
        (is (java.util.Arrays/equals rnp (rf/trailing-rnp typed)))))))

(deftest reflexive-interest-wire
  (let [rnp (rf/rnp!)
        ri (rf/make-reflexive-interest rnp (name/from-uri "/arg/1")
                                       {:lifetime 1000})
        typed (rf/interest-name-typed ri)]
    (is (rf/reflexive-name? typed))
    (is (java.util.Arrays/equals rnp (rf/leading-rnp typed)))
    (is (= "/arg/1" (name/uri (rf/reflexive-suffix typed))))
    (testing "the first component's type is 59 on the wire"
      (let [interest-value (:value (tlv/read-tlv ri 0))
            name-value (some (fn [{:keys [type value]}]
                               (when (= type 7) value))
                             (tlv/walk interest-value))
            [{c-type :type} :as comps] (tlv/walk name-value)]
        (is (= 59 c-type))
        (is (= 3 (count comps)))))))  ; RNC + /arg/1 = 3 components

(deftest reflexive-and-trigger-data-wire
  (let [rnp (rf/rnp!)
        ri-name (rf/reflexive-name rnp (name/from-uri "/arg/1"))
        ti-name (rf/trigger-name (name/from-uri "/demo/rf") rnp)
        rd (rf/make-reflexive-data ri-name "RD-CONTENT")
        td (rf/make-trigger-data ti-name "TD-OK")]
    (testing "RD has a reflexive name and the content"
      (let [dname (rf/data-name-typed rd)
            parsed (pkt/parse-data rd)]
        (is (rf/reflexive-name? dname))
        (is (java.util.Arrays/equals rnp (rf/leading-rnp dname)))
        (is (= "RD-CONTENT" (tlv/utf8-str (:content parsed))))))
    (testing "TD has a trigger name and the content"
      (let [dname (rf/data-name-typed td)
            parsed (pkt/parse-data td)]
        (is (rf/trigger-name? dname))
        (is (java.util.Arrays/equals rnp (rf/trailing-rnp dname)))
        (is (= "TD-OK" (tlv/utf8-str (:content parsed))))))
    (testing "DigestSha256 signature covers the signed portion incl. SignatureInfo"
      (let [parsed (pkt/parse-data rd)
            md (MessageDigest/getInstance "SHA-256")]
        (is (= 0 (:sig-type (:sig-info parsed))))
        (is (= 32 (alength (:sig-value parsed))))
        (is (java.util.Arrays/equals
             (:sig-value parsed)
             (.digest md (:signed-portion parsed))))))))

(deftest lp-wrapped-packets-are-accepted
  (let [rnp (rf/rnp!)
        ti (rf/make-trigger-interest (name/from-uri "/demo/rf") rnp)
        wrapped (lp/wrap ti)]
    (let [typed (rf/interest-name-typed wrapped)]
      (is (rf/trigger-name? typed))
      (is (java.util.Arrays/equals rnp (rf/trailing-rnp typed)))))
  (let [rnp (rf/rnp!)
        rd (rf/make-reflexive-data
            (rf/reflexive-name rnp (name/from-uri "/arg/1")) "RD")
        wrapped (lp/wrap rd)]
    (let [typed (rf/data-name-typed wrapped)]
      (is (rf/reflexive-name? typed)))))

;; ---------------------------------------------------------------------------
;; End-to-end exchange: icn-clj consumer and producer, no forwarder
;; ---------------------------------------------------------------------------

(deftest udp-loopback-exchange
  (let [psock (udp/open 0)
        pport (udp/port psock)
        csock (udp/open 0)
        seen-rd (atom nil)
        server (future
                 (rf/rf-serve!
                  {:socket psock}
                  {:prefix (name/from-uri "/demo/rf")
                   :suffix (name/from-uri "/arg/1")
                   :on-rd (fn [rd-name rnp follow-up?]
                            (reset! seen-rd
                                    {:rd-name rd-name :rnp rnp
                                     :follow-up? follow-up?}))}))]
    (try
      (let [{:keys [td rnp ti-name ri-name rd-cached]}
            (rf/rf-fetch! {:socket csock :host "127.0.0.1" :port pport}
                          {:prefix (name/from-uri "/demo/rf")
                           :timeout-ms 500 :retx 2 :probe? true})]
        (is (= "TD-OK" (tlv/utf8-str (:content td))))
        (is (rf/trigger-name? ti-name))
        (is (rf/reflexive-name? ri-name))
        (is (rf/reflexive-name? (:rd-name @seen-rd)))
        (is (java.util.Arrays/equals rnp (:rnp @seen-rd)))
        (is (not (:follow-up? @seen-rd)))
        ;; no forwarder, so the probe RI goes unanswered: not cached
        (is (false? rd-cached)))
      (finally
        (udp/close! psock)  ; unblocks the serve loop
        (try (deref server 2000 nil)
             (catch java.util.concurrent.ExecutionException _ nil)
             (catch Exception _ nil))
        (udp/close! csock)))))

(deftest tcp-loopback-exchange
  (let [listener (ServerSocket. 0 1 (java.net.InetAddress/getByName "127.0.0.1"))
        port (.getLocalPort listener)
        server (future
                 (let [sock (.accept listener)]
                   (rf/rf-serve!
                    {:face (stream/wrap-socket sock
                                               (str "tcp://127.0.0.1:" port))}
                    {:prefix (name/from-uri "/demo/rf")
                     :suffix (name/from-uri "/arg/1")})))
        cface (stream/open-tcp "127.0.0.1" port)]
    (try
      (let [{:keys [td]} (rf/rf-fetch! {:face cface}
                                       {:prefix (name/from-uri "/demo/rf")
                                        :timeout-ms 500 :retx 2})]
        (is (= "TD-OK" (tlv/utf8-str (:content td)))))
      (finally
        (stream/close! cface)  ; EOF ends the serve loop
        (try (deref server 2000 nil)
             (catch java.util.concurrent.ExecutionException _ nil)
             (catch Exception _ nil))
        (.close listener)))))

(deftest fetch-times-out-without-a-producer
  (let [csock (udp/open 0)]
    (try
      (is (thrown-with-msg? clojure.lang.ExceptionInfo #"timed out"
                            (rf/rf-fetch!
                             {:socket csock :host "127.0.0.1" :port 9} ; discard
                              {:prefix (name/from-uri "/demo/rf")
                               :timeout-ms 200 :retx 0})))
      (finally
        (udp/close! csock)))))

(deftest producer-ignores-triggers-outside-its-prefix
  (let [psock (udp/open 0)
        pport (udp/port psock)
        csock (udp/open 0)
        server (future
                 (rf/rf-serve! {:socket psock}
                               {:prefix (name/from-uri "/other/prefix")
                                :suffix (name/from-uri "/arg/1")}))]
    (try
      (is (thrown-with-msg? clojure.lang.ExceptionInfo #"timed out"
                            (rf/rf-fetch!
                             {:socket csock :host "127.0.0.1" :port pport}
                             {:prefix (name/from-uri "/demo/rf")
                              :timeout-ms 200 :retx 0})))
      (finally
        (udp/close! psock)
        (try (deref server 2000 nil)
             (catch java.util.concurrent.ExecutionException _ nil)
             (catch Exception _ nil))
        (udp/close! csock)))))

(deftest producer-sends-follow-up-reflexive-interest
  (let [psock (udp/open 0)
        pport (udp/port psock)
        csock (udp/open 0)
        seen-rd (atom [])
        server (future
                 (rf/rf-serve!
                  {:socket psock}
                  {:prefix (name/from-uri "/demo/rf")
                   :suffix (name/from-uri "/arg/1")
                   :suffix-2 (name/from-uri "/arg/2")
                   :follow-up-delay-ms 100
                   :on-rd (fn [rd-name _ follow-up?]
                            (swap! seen-rd conj
                                   {:name rd-name :follow-up? follow-up?}))}))]
    (try
      (let [{:keys [td]} (rf/rf-fetch! {:socket csock :host "127.0.0.1" :port pport}
                                       {:prefix (name/from-uri "/demo/rf")
                                        :timeout-ms 500 :retx 2})]
        (is (= "TD-OK" (tlv/utf8-str (:content td)))))
      ;; The producer's follow-up RI (after 100ms) lands on the consumer's own
      ;; socket; answer it with Reflexive Data like a forwarder-less consumer.
      (let [deadline (+ (System/currentTimeMillis) 2000)]
        (loop []
          (when (and (< (count @seen-rd) 2)
                     (< (System/currentTimeMillis) deadline))
            (.setSoTimeout csock 1000)
            (try
              (let [{:keys [payload host port]} (udp/receive! csock)
                    iname (rf/interest-name-typed payload)]
                (when (rf/reflexive-name? iname)
                  (udp/send! csock (rf/make-reflexive-data iname "RD-CONTENT")
                             host port)))
              (catch java.net.SocketTimeoutException _ nil))
            (recur))))
      (is (= 2 (count @seen-rd)))
      (is (not (:follow-up? (first @seen-rd))))
      (is (:follow-up? (second @seen-rd)))
      (is (= "/arg/2" (name/uri (rf/reflexive-suffix
                                 (:name (second @seen-rd))))))
      (finally
        (udp/close! psock)
        (try (deref server 2000 nil)
             (catch java.util.concurrent.ExecutionException _ nil)
             (catch Exception _ nil))
        (udp/close! csock)))))
