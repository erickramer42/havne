foreach(_name
        OutOfMemoryAnywhereInCreateIsAnsweredNotThrown)
    set_tests_properties(J2534ConnectTest.${_name} PROPERTIES TIMEOUT 120)
endforeach()
