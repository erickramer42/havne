    static void onFrame(const ecuio_frame_t* frame, void* user_data);
    void handleFrameInternal(const ecuio_frame_t* frame,
                             HostClock::time_point arrived);
    // Core's values callback (ADR-0024): WORKER thread, stages a frame's
    // values under m_valuesMutex
    static void onValues(const ecuio_value_batch_t* batch, void* user_data);
    // GUI thread, before the session starts: sizes the staging for set
    void prepareValueStaging(const ecuio_signal_set_t* set);
    // Core's conditions callback (ADR-0063): WORKER thread, each
    // event into its condition's slot under m_conditionsMutex
    static void onConditions(const ecuio_condition_event_t* events,
                             uint32_t count, void* user_data);
    // GUI thread: no slots for any attach, every event passed by
    void clearConditionStaging();
    void triageStep();
    // GUI thread: set (nullptr: none) attached to session, judged with its
    // signal file, and the model's rows; false with *why core's words,
    // nothing changed. Core copies the set. The set before keeps its slots
    // and its rows' copy, so its firings that arrive later are still lines.
    // The caller flushes the window first (applySavedConditions).
    bool attachConditions(ecuio_session_t* session,
                          const ecuio_condition_set_t* set, QString* why);
    // GUI thread, before the start: the replay's own copy, else the saved set
    void attachSessionConditions(ecuio_session_t* session, const QString& uri);
    // Why an edit saved now waits ("applies when this recording ends"),
    // "" when it can be judged at once
    QString conditionsWait() const;
    // The saved set judged now: attached to the session, or shown offline
    void applySavedConditions();
    // A session's end (or a start that failed): nothing judged, no edit
    // waiting, the saved set's rows shown offline
    void endSessionConditions();
    // The activity lines of the connect's attach, written after "Session:"
    QStringList m_conditionsLines;
    // The saved file read again: conditionsProblem and the offline rows
    void loadSavedConditions();
    // The model's rows of the saved set with no session
    void showSavedConditions();
    // The tick's half: the window's events into the model and the
    // activity log, then the states core keeps
    void flushConditions(ecuio_session_t* session);
    // alertLevels from the model; emits on a change
    void judgeAlertLevels();
    // A replay's recording's conditions.json when its hash is the
    // header's; nullptr otherwise, with *unused why when the header names
    // one ("doesn't match its hash")
    ConditionSetPtr recordingConditions(const QString& uri, QString* unused);
    // GUI thread: swaps the staging out and drains it, each sample's wait
    // into the delivery figures and each signal's window into the model's
    // batch
    void drainValues();
    // GUI thread: drainValues, then the batch into the model (the tick,
    // and once more at disconnect)
    void flushValues();
    void applyFrameLoggingEnv();
    // Where recordings go: the test root, else Documents/Havne/recordings;
    // "" with no Documents folder
    QString recordingsRoot() const;
    // The earlier product name's recordings, read but never written: the
    // test root, else Documents/<earlierProductName()>/recordings; "" when
    // that's recordingsRoot() itself or there's no Documents folder
    QString earlierRecordingsRoot() const;
    // Before the session starts: the recorder opened on recordingsRoot()
    // and attached, when the switch is on and the URI isn't a replay's
    void startRecording(ecuio_session_t* session, const QString& uri);
    // A recorder opened on recordingsRoot() with the app's caller lines
    // and the session's signal file, and attached to it; nullptr, with
    // the reason logged after `failed` ("Recording failed"), and given
    // to `reason` when the caller wants it, when it can't be
    ecuio_recorder_t* openRecorder(ecuio_session_t* session, const QString& uri,
                                   const QString& failed,
                                   QString* reason = nullptr,
                                   uint32_t flags = 0);
    // armedWhy, judged again; armedWhyChanged when it differs
    void judgeArmedWhy();
    QString armedRefusal() const;
    // An armed recorder's windows against the last poll: the opened and
    // closed lines, armedStateChanged on a change
    void pollArmed(const ecuio_recorder_state_t& st);
    // The armed recorder's end: its last window's line and a line saying
    // what it wrote
    void endArmed();
    // logNotice, with its change signal when it changes
    void setLogNotice(const QString& text);
    // m_recorder from here, its folder shown and its marks from 0
    void adoptRecorder(ecuio_recorder_t* recorder);
    // Its last notes, then closed with why; "" with nothing open. A log
    // ends with it: the whole set asked again while the session runs,
    // its readout's last count, logStopped (byUser: Stop log's). An end
    // not byUser is told on the Dashboard: told, or "Log ended: <why>"
    void stopRecording(const QString& why, bool byUser = false,
                       const QString& told = QString());
    // The log's folder size, its files' sum (a handful, stat'd once a
    // second on the GUI thread)
    void countLogBytes();
    // The tick: a write that failed stops the recording, once
    void pollRecording();
    void onCoalesceTick();
    // An activity line core's recording writes in its own form (a link
    // transition, a sleep): shown, never noted
    void logUnnoted(const QString& line);
    // The connect thread's take for a created session, and the apply's
    // half: the refusal's line, and a release if the switch went off
    // meanwhile (bridge_awake.cpp)
    void holdAwake(ecuio_session_t* session);
    void applyAwake(ecuio_session_t* session);
    void writePickLine();
    void notePickParked();
    void notifyDropped();   // GUI thread: emit droppedFramesChanged if the count moved
    void notifyFrameCounts();   // GUI thread: frameCount and guiNotifyCount, if they moved
    void destroySessionLocked();  // the destructor's teardown; disconnectSession tears down on its own thread

    FrameListModel* m_frameLog = nullptr;
    FrameIdModel* m_frameIds = nullptr;
    RecordingImport* m_recordingImport = nullptr;

    QTimer* m_coalesceTimer = nullptr;
    // flushConditions' parts: the set before's firings with each key's tone
    // asked, a line for each firing, and the states core keeps into the model
    void
    gatherFiringsBefore(const std::vector<ConditionSlot>* before,
                        std::vector<ConditionFiring>& fired,
                        const std::function<void(uint32_t, uint64_t*)>& ask);
    QStringList firingLines(const std::vector<ConditionFiring>& fired,
                            const std::vector<ConditionSlot>* full,
                            const std::vector<ConditionSlot>* before) const;
    void applyConditionStates(ecuio_session_t* session);
    SignalListModel* m_signalModel = nullptr;
    LiveSignalModel* m_liveSignalModel = nullptr;
    QString connectCoreOnly(const QString& uri, ecuio_session_t** out_session);
    // A replay:// URI selecting the profile its recording names (or that
    // copy's own name, rec.<16 hex>), with the recording's signals.json
    // there and matching its hash: the URI that decodes with those bytes
    // (ADR-0051): the copy's own, loaded and registered as
    // rec.<16 hex> for the bridge's life. Any other URI,
    // or a copy missing, changed or refused, comes back as given, with a
    // log line saying why. GUI thread, before the connect.
    QString replayUriWithOwnSignals(const QString& uri);
    // The log line naming the profile a replayed recording was made under,
    // and saying so when it holds no signal values (never its path)
    void logReplayMadeUnder(const QString& uri);
    QString startSession(ecuio_session_t* session, const QString& uri);
    // The async connect's end on the GUI thread: the pending session
    // started and applied (err "" so far), connecting cleared, the result
    void finishConnect(const QString& uri, QString err, const ConsentNeed& need);
    void applyConnectedState(ecuio_session_t* session, const QString& uri);
    // What applyConnectedState read from the session and found in the
    // members, for the emits that follow without the session
    struct ConnectedNews {
        ecuio_session_info_t info{};
        bool haveInfo = false;
        const ecuio_signal_set_t* set = nullptr;
        bool pickLine = false;
        QStringList conditionsLines;
        bool replayWasFinished = false;
        bool hadRefusedUnnamed = false;
        bool hadSilentModules = false;
        bool hadDiagnostics = false;
    };
    void applySessionMembers(ecuio_session_t* session, const QString& uri,
                             ConnectedNews* news);
    void announceConnected(const QString& uri, const ConnectedNews& news);
    // The session a handler's disconnect gave up during a connect's
    // emits, torn down when they end
    bool m_applyingConnect = false;
    ecuio_session_t* m_teardownHeld = nullptr;
    void startTeardown(ecuio_session_t* session, const QString& uri);
    void pollLinkHealth();
    // What each channel's ECU said it supports, logged once per update
    void pollChannelSupport();
    void applyRefusals();
    // Each tick: silentModules from what core says of the session's modules
    void pollSilentModules();
    // The signals core reports its frames come without (ADR-0039):
    // read each tick into m_absentRead (sized at connect), handed to the
    // model when they differ from m_absentIds
    void pollAbsentSignals();
    // Sets the default pick (cli/default_pick.h), with the ticks once the
    // model holds the set; false when a log or no asking leaves it alone
    bool applyDefaultPick(ecuio_session_t* session, bool withTicks, bool again);
    // Each tick: a pick owed is set, and one whose requests the walk
    // dropped since is set again, so core judges if it still asks anything
    void pollDefaultPick();
    // Live's "not asked" rows, read each tick into m_unaskedRead (sized at
    // connect), handed to the model when the list changes
    void pollUnaskedSignals();
    // Each row's label as the session settled it (ADR-0083), each tick
    void pollSignalLabels();
    // What each channel's ECU said it is (ADR-0021), logged once complete
    void pollChannelIdentity();
    // Channel 0's VIN into m_vin once core has it in (ECUIO_IDENTITY_VIN)
    void takeVin(const ecuio_channel_identity_t& s);
    void pollReplayEnd();   // the tick: "Replay finished" once, at the end of the file
    void pollSleep();       // the tick: "Asleep for N s" after a sleep
    // What each channel's ECU reported of its diagnostics (ADR-0037),
    // logged once per completed read
    void pollChannelDiagnostics();
    void rebuildDiagnostics();
    void pollModuleCodes();
    void resetModuleCodes();
    void queueModuleCodes(uint32_t channel);
    QByteArray clearFileText(const ecuio_channel_diagnostics_t* reports,
                             const uint32_t* channels, uint32_t n) const;
    QString saveClearFile(const QByteArray& text);
    void advanceCodesVisit();
    void nextCodesModule();
    bool stepCodesVisit();
    bool stepStandardCodes(uint32_t c, bool have,
                           const ecuio_channel_diagnostics_t& d, bool late);
    QVariantMap previewObdbBytes(const QByteArray& bytes,
                                 const QString& refusal, int modelYear,
                                 const QString& name);
    QStringList unchosenTalkers(const QString& profile) const;
    ecuio_signal_file_t* mergeTogether(const PluginStore::Parts& parts,
                                       const QString& own,
                                       const QString& talker,
                                       QVariantMap* answer);
    const ecuio_signal_file_t*
    togetherFileOf(const ecuio_signal_set_t* set) const;
    void releaseTogether(bool all);
    void holdUriSet(const QString& uri);
    void endTeardown();
    // A signal file into the plugin store, as a new plugin or a variant
    QVariantMap keepFile(const QByteArray& file, const QString& into,
                         const QString& variant, const QString& vehicle);
