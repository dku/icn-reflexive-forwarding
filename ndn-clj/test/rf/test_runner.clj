(ns rf.test-runner
  (:require [clojure.test :as t]
            [icn-clj.reflexive-test]))

(defn -main [& _]
  (let [{:keys [fail error]}
        (apply t/run-tests '[icn-clj.reflexive-test])]
    (shutdown-agents)
    (System/exit (if (and (zero? fail) (zero? error)) 0 1))))
