foreach(_name
        AStatisticsAskDuringAMeansPassIsAnsweredBeforeItEnds
        ANewerMeansAskReplacesAPassThatGaveWay
        ANewerStretchesAskStalesTheOlderPassOrLeavesItAlone
        ACloseStopsAStretchesPassUnderWay
        AStopInAPassesSecondCallEndsIt)
    set_tests_properties(RecordingViewTest.${_name} PROPERTIES PROCESSORS 2)
endforeach()

set_tests_properties(BridgeTest.ASocketCanCarLinkWaitsForConsent
    BridgeTest.ASocketCanRecordingNamesThePickedVehicle PROPERTIES
    RESOURCE_LOCK vcan0)
