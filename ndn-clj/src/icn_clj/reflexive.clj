(ns icn-clj.reflexive
  "Reflexive Forwarding for NDN (draft-irtf-icnrg-reflexive-forwarding-02),
  NDN-RF/1 wire profile (see PROFILE.md of the icn-reflexive-forwarding
  repository):

    * ReflexiveNameComponent (RNC): name component TLV type 59 (0x3B),
      critical, carrying the Reflexive Name Prefix (RNP), 16 random bytes.
    * Reflexive Interest (RI): the RNC is the LEADING component of the Name.
    * Trigger Interest (TI): the RNC is the TRAILING component of the Name.
    * Reflexive Data (RD): Data whose Name starts with the RNC.
    * Trigger Data (TD): Data answering the Trigger Interest.

  rf-fetch! runs the consumer side of the exchange (send TI, answer RI with
  RD, collect TD); rf-serve! runs the producer side (answer TI with RI,
  collect RD, send TD). Both work over any icn-clj transport: a stream face
  from icn-clj.face.stream, or a UDP socket (a direct producer, or a forwarder
  such as NDNd with the reflexive-forwarding patch).

  This namespace lives in the icn-reflexive-forwarding repository under
  ndn-clj/ (not in the icn-clj library); consumers add that directory as a
  git dependency with :deps/root \"ndn-clj\", like the RICE port."
  (:require [icn-clj.tlv :as tlv]
            [icn-clj.name :as name]
            [icn-clj.packet :as pkt]
            [icn-clj.lp :as lp]
            [icn-clj.face.udp :as udp]
            [icn-clj.face.stream :as stream])
  (:import [java.security MessageDigest SecureRandom]
           [java.net DatagramSocket SocketException SocketTimeoutException]
           [java.io EOFException]
           [java.nio.channels ClosedChannelException]))

;; ---------------------------------------------------------------------------
;; ReflexiveNameComponent and the Reflexive Name Prefix
;; ---------------------------------------------------------------------------

(def RNC-TYPE 59)
(def DEFAULT-RNP-LENGTH 16)

(defn rnp!
  "A fresh Reflexive Name Prefix: 16 random octets (RFC 9562-style entropy)."
  ^bytes []
  (let [b (byte-array DEFAULT-RNP-LENGTH)]
    (.nextBytes (SecureRandom.) b)
    b))

(defn rnc
  "Wrap RNP bytes in a ReflexiveNameComponent (TLV type 59)."
  [^bytes rnp]
  {:type RNC-TYPE :value rnp})

(defn rnc?
  "True when component is a ReflexiveNameComponent."
  [component]
  (and (map? component) (= RNC-TYPE (:type component))))

;; ---------------------------------------------------------------------------
;; Reflexive and Trigger Names (typed components)
;; ---------------------------------------------------------------------------

(defn- comp->bytes ^bytes [c]
  (if (bytes? c) c (tlv/utf8 (str c))))

(defn- component=
  "Component-wise equality by content; typed components (maps) also compare
  :type."
  [a b]
  (if (map? a)
    (and (map? b)
         (= (:type a) (:type b))
         (java.util.Arrays/equals ^bytes (:value a) ^bytes (:value b)))
    (and (not (map? b))
         (java.util.Arrays/equals (comp->bytes a) (comp->bytes b)))))

(defn names=?
  "Name equality by component content (typed components compare by type and
  value content)."
  [a b]
  (let [a (vec a) b (vec b)]
    (and (= (count a) (count b))
         (every? true? (map component= a b)))))

(defn reflexive-name?
  "True when the name starts with a ReflexiveNameComponent (a Reflexive Name:
  the Name of Reflexive Interests and Reflexive Data)."
  [components]
  (boolean (and (seq components) (rnc? (first components)))))

(defn trigger-name?
  "True when the name ends with a ReflexiveNameComponent (a Trigger Name: the
  Name of Trigger Interests and Trigger Data)."
  [components]
  (boolean (and (seq components) (rnc? (peek (vec components))))))

(defn leading-rnp
  "The RNP bytes of a Reflexive Name, or nil."
  [components]
  (when (reflexive-name? components)
    (:value (first components))))

(defn trailing-rnp
  "The RNP bytes of a Trigger Name, or nil."
  [components]
  (when (trigger-name? components)
    (:value (peek (vec components)))))

(defn rnp-of
  "The RNP of a Trigger or Reflexive Name: the leading RNC of a Reflexive
  Name, otherwise the trailing RNC of a Trigger Name."
  [components]
  (or (leading-rnp components) (trailing-rnp components)))

(defn uri
  "Render a name for logs; typed components print canonically as
  <type>=<hex> (the NDN-RF/1 rendering of a ReflexiveNameComponent)."
  [components]
  (str "/"
       (clojure.string/join
        "/"
        (map (fn [c]
               (cond
                 (map? c) (str (:type c) "=" (tlv/bytes->hex (:value c)))
                 (bytes? c) (tlv/utf8-str c)
                 :else (str c)))
             components))))

(defn trigger-name
  "Append an RNC carrying rnp to prefix: the Name of a Trigger Interest."
  [prefix ^bytes rnp]
  (conj (mapv comp->bytes prefix) (rnc rnp)))

(defn reflexive-name
  "Prepend an RNC carrying rnp to suffix: the Name of a Reflexive Interest."
  [^bytes rnp suffix]
  (into [(rnc rnp)] (mapv comp->bytes suffix)))

(defn trigger-prefix
  "The Trigger Name without its trailing RNC."
  [components]
  (when (trigger-name? components)
    (pop (vec components))))

(defn reflexive-suffix
  "The Reflexive Name without its leading RNC."
  [components]
  (when (reflexive-name? components)
    (subvec (vec components) 1)))

;; ---------------------------------------------------------------------------
;; Typed names in raw packets
;; ---------------------------------------------------------------------------

(defn- name-tlv-value
  "The Name TLV value inside a top-level L3 packet, or nil."
  ^bytes [^bytes l3]
  (when l3
    (some (fn [{:keys [type value]}] (when (= type name/NAME-TYPE) value))
          (tlv/walk (:value (tlv/read-tlv l3 0))))))

(defn interest-name-typed
  "Typed components of an Interest packet's Name; nil when the packet is not
  an Interest. LP-wrapped packets are accepted."
  [^bytes packet]
  (let [l3 (lp/unwrap packet)]
    (when (and l3 (= (:type (tlv/read-tlv l3 0)) pkt/INTEREST-TYPE))
      (some-> (name-tlv-value l3) (name/parse-typed)))))

(defn data-name-typed
  "Typed components of a Data packet's Name; nil when the packet is not a
  Data packet. LP-wrapped packets are accepted."
  [^bytes packet]
  (let [l3 (lp/unwrap packet)]
    (when (and l3 (= (:type (tlv/read-tlv l3 0)) pkt/DATA-TYPE))
      (some-> (name-tlv-value l3) (name/parse-typed)))))

;; ---------------------------------------------------------------------------
;; Interest and Data builders
;; ---------------------------------------------------------------------------

(defn make-trigger-interest
  "Encode a Trigger Interest for prefix carrying rnp as the trailing RNC.
  Extra opts go to packet/encode-interest."
  ^bytes [prefix ^bytes rnp & [opts]]
  (pkt/encode-interest (assoc opts :name (trigger-name prefix rnp))))

(defn make-reflexive-interest
  "Encode a Reflexive Interest with rnp as the leading RNC and suffix naming
  the object(s) to fetch from the consumer."
  ^bytes [^bytes rnp suffix & [opts]]
  (pkt/encode-interest (assoc opts :name (reflexive-name rnp suffix))))

(defn sha256-signer
  "DigestSha256 signer for packet/build-data (SignatureType 0): the signature
  value is the SHA-256 digest of the signed portion including SignatureInfo,
  per the NDN spec."
  []
  (fn [^bytes base-signed]
    (let [md (MessageDigest/getInstance "SHA-256")
          sig-info (tlv/tlv pkt/SIG-INFO (tlv/tlv pkt/SIG-TYPE (tlv/nni 0)))]
      {:sig-info sig-info
       :sig-value (tlv/tlv pkt/SIG-VALUE
                           (.digest md (tlv/cat-bytes base-signed sig-info)))})))

(defn make-reflexive-data
  "Encode Reflexive Data: Data answering a Reflexive Interest (same Name, with
  the leading RNC)."
  ^bytes [ri-name content & [opts]]
  (pkt/build-data
   {:name ri-name
    :meta (get opts :meta {:freshness 0})
    :content (if (nil? content) "RD-CONTENT" content)
    :signer (get opts :signer (sha256-signer))}))

(defn make-trigger-data
  "Encode Trigger Data: Data answering a Trigger Interest (same Name, with the
  trailing RNC)."
  ^bytes [ti-name content & [opts]]
  (pkt/build-data
   {:name ti-name
    :meta (get opts :meta {})
    :content (if (nil? content) "TD-OK" content)
    :signer (get opts :signer (sha256-signer))}))

;; ---------------------------------------------------------------------------
;; Transport abstraction (stream face or UDP socket)
;; ---------------------------------------------------------------------------

(defn- transport-send!
  [t ^bytes data & [host port]]
  (if-let [face (:face t)]
    (stream/send! face data)
    (udp/send! ^DatagramSocket (:socket t) data
               (or host (:host t)) (int (or port (:port t))))))

(defn- transport-recv!
  "Receive one packet (raw wire bytes) with a per-attempt timeout. Returns
  nil on timeout, {:closed true} when the face hits EOF or the socket is
  closed, {:payload bytes} for stream faces, and
  {:payload bytes :host h :port p} for UDP sockets."
  [t timeout-ms]
  (if-let [face (:face t)]
    (let [face (stream/set-timeout! face timeout-ms)]
      (try
        (if-let [p (stream/receive! face)]
          {:payload p}
          {:closed true})
        (catch SocketTimeoutException _ nil)
        (catch EOFException _ {:closed true})
        (catch ClosedChannelException _ {:closed true})))
    (let [sock ^DatagramSocket (:socket t)]
      (.setSoTimeout sock (int timeout-ms))
      (try
        (udp/receive! sock)
        (catch SocketTimeoutException _ nil)
        (catch SocketException _
          ;; an externally closed socket unblocks the receive loop
          {:closed true})))))

(defn- closed? [recv] (:closed recv))

;; ---------------------------------------------------------------------------
;; Consumer side: TI -> RI (answer with RD) -> TD
;; ---------------------------------------------------------------------------

(defn- rd-cached?
  "Re-express the Reflexive Interest and wait: Data means the forwarder cached
  the Reflexive Data; a timeout means it did not. Returns true when cached."
  [t ri-name timeout-ms]
  (transport-send!
   t (make-reflexive-interest (leading-rnp ri-name)
                              (reflexive-suffix ri-name)
                              {:lifetime timeout-ms}))
  (when-let [recv (transport-recv! t timeout-ms)]
    (boolean (data-name-typed (:payload recv)))))

(defn rf-fetch!
  "Consumer side of the Reflexive Forwarding exchange (TI -> RI -> RD -> TD).

  transport: {:face face} (stream face) or {:socket sock :host h :port p}
  (UDP; a direct producer or a forwarder).
  opts:
    :prefix      producer prefix components (required)
    :rnp         RNP bytes (default: a fresh random RNP)
    :rd-content  bytes or string served as Reflexive Data (default \"RD-CONTENT\")
    :timeout-ms  per-attempt timeout (default 4000)
    :retx        TI retransmissions after a timeout (default 2)
    :lifetime    Interest lifetime ms (default 4000)
    :probe?      after the TD, re-express the RI name and expect a timeout,
                 i.e. verify the forwarder did not cache the RD (default false)
    :log         (fn [msg]) event tracer (default: silent)

  Returns {:td parsed-data, :rnp bytes, :ti-name components, :ri-name
  components, :attempts n}, plus :rd-cached bool when :probe? was set.
  Throws (ex-info \"Trigger Interest timed out\") when the TD never arrives."
  [transport {:keys [prefix rnp rd-content timeout-ms retx lifetime probe? log]
              :or {rd-content "RD-CONTENT" timeout-ms 4000 retx 2 lifetime 4000}}]
  (let [rnp (or rnp (rnp!))
        ti-name (trigger-name prefix rnp)
        ti (make-trigger-interest prefix rnp {:lifetime lifetime})
        log! (or log (fn [_] nil))
        deadline (fn []
                   (throw (ex-info "Trigger Interest timed out"
                                   {:ti-name ti-name})))]
    (log! (str "SENT-TI " (uri ti-name)))
    (transport-send! transport ti)
    (loop [sent 1 ri-name nil]
      (if-let [recv (transport-recv! transport timeout-ms)]
        (if (closed? recv)
          (deadline)
          (let [payload (:payload recv)
                iname (interest-name-typed payload)
                dname (data-name-typed payload)]
            (cond
              (and iname (reflexive-name? iname))
              (do (log! (str "GOT-RI " (uri iname)))
                  (transport-send! transport
                                   (make-reflexive-data iname rd-content)
                                   (:host recv) (:port recv))
                  (log! (str "SENT-RD " (uri iname)))
                  (recur sent iname))

              (and dname (names=? dname ti-name))
              (let [parsed (pkt/parse-data (lp/unwrap payload))
                    content (tlv/utf8-str (:content parsed))
                    cached? (when probe?
                              (rd-cached? transport ri-name 800))]
                (log! (str "GOT-TD content=" content))
                (when probe?
                  (log! (if cached? "RD-WAS-CACHED-FAIL" "RD-NOT-CACHED")))
                (cond-> {:td parsed :rnp rnp :ti-name ti-name
                         :ri-name ri-name :attempts sent}
                  probe? (assoc :rd-cached (boolean cached?))))

              :else
              (recur sent ri-name))))
        (if (< sent (inc retx))
          (do (transport-send! transport ti)
              (recur (inc sent) ri-name))
          (deadline))))))

;; ---------------------------------------------------------------------------
;; Producer side: TI -> RI, RD -> TD (serve loop)
;; ---------------------------------------------------------------------------

(defn rf-serve!
  "Producer side of the Reflexive Forwarding exchange: serve Trigger Interests
  with Reflexive Interests, collect the Reflexive Data, and answer with the
  Trigger Data.

  transport: {:face face} (stream face; serves until EOF) or {:socket sock}
  (UDP; replies go to each datagram's source address, so it serves a direct
  consumer or a forwarder alike).
  opts:
    :prefix        components served; only Trigger Interests whose prefix
                   (Name minus the trailing RNC) matches are answered
                   (default: answer every Trigger Interest)
    :suffix        components of the Reflexive Interest suffix (default [])
    :suffix-2      suffix of a follow-up RI sent :follow-up-delay-ms after the
                   TD (default nil = no follow-up)
    :follow-up-delay-ms (default 3500)
    :td            (fn [ti-name rnp] content) for the Trigger Data
                   (default \"TD-OK\")
    :on-rd         (fn [rd-name rnp follow-up?]) called per Reflexive Data
    :log           (fn [msg]) event tracer (default: silent)
    :stop?         (fn [] truthy stops the loop between packets)
    :timeout-ms    per-packet receive timeout (default 2000; the loop retries)

  Returns when the face hits EOF, the socket is closed, or :stop? is truthy."
  [transport {:keys [prefix suffix suffix-2 follow-up-delay-ms td on-rd log
                     stop? timeout-ms]
              :or {suffix [] follow-up-delay-ms 3500 timeout-ms 2000}}]
  (let [td-fn (or td (constantly "TD-OK"))
        log! (or log (fn [_] nil))
        prefix-b (when prefix (mapv comp->bytes prefix))
        pending (atom {})  ; rnp hex -> {:ti-name components :td-sent? bool}
        accept-trigger? (fn [iname]
                          (if prefix-b
                            (name/prefix-of? prefix-b (trigger-prefix iname))
                            true))
        on-trigger (fn [iname host port]
                     (when-let [rnp (trailing-rnp iname)]
                       (when (accept-trigger? iname)
                         (let [ti-name (vec iname)
                               key (tlv/bytes->hex rnp)]
                           (swap! pending update key
                                  (fn [e] (or e {:ti-name ti-name :td-sent? false})))
                           (log! (str "GOT-TI " (uri ti-name)))
                           (transport-send! transport
                                            (make-reflexive-interest rnp suffix)
                                            host port)))))
        on-reflexive-data (fn [dname payload host port]
                            (when-let [rnp (leading-rnp dname)]
                              (let [key (tlv/bytes->hex rnp)
                                    {:keys [ti-name td-sent?]} (get @pending key)
                                    follow-up? (boolean (and ti-name td-sent?))]
                                (when on-rd (on-rd dname rnp follow-up?))
                                (when (and ti-name (not td-sent?))
                                  (swap! pending assoc key
                                         {:ti-name ti-name :td-sent? true})
                                  (transport-send!
                                   transport
                                   (make-trigger-data ti-name (td-fn ti-name rnp))
                                   host port)
                                  (log! (str "SENT-TD " (uri ti-name)))
                                  (when suffix-2
                                    (let [fwd-host host fwd-port port]
                                      (future
                                        (Thread/sleep follow-up-delay-ms)
                                        (log! "SENT-FOLLOWUP-RI")
                                        (transport-send!
                                         transport
                                         (make-reflexive-interest rnp suffix-2)
                                         fwd-host fwd-port))))))))]
    (loop []
      (if (and stop? (stop?))
        nil
        (let [recv (transport-recv! transport timeout-ms)]
          (cond
            (closed? recv)
            nil

            (nil? recv)
            (recur)  ; timeout: re-check :stop? and keep serving

            :else
            (let [payload (:payload recv)
                  host (:host recv)
                  port (:port recv)]
              (if-let [iname (interest-name-typed payload)]
                (on-trigger iname host port)
                (when-let [dname (data-name-typed payload)]
                  (on-reflexive-data dname payload host port)))
              (recur))))))))
