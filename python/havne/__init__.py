# File/layer: python/havne/__init__.py | Python 3.11+, the havne package
# Testing: python/tests (PythonTest.*)
#
# Havne's core from Python (ADR-0053): ctypes over the C ABI, the shared
# core's exports and nothing else. Importing it finds and loads the core
# library (HAVNE_LIBRARY, else the package's own folder) and refuses one
# of another version.
#
#   import havne
#   with havne.Session("mock://demo?profile=obd2") as s:
#       values = s.values()
#       s.start()
#       for v in values:
#           print(v.name, v.value, v.unit)

"""Havne's core from Python: sessions, recordings and the simulated ECU"""

from ._version import __version__
from ._lib import path as library_path, version as core_version
from .errors import (CheckFailed, Error, ExprRefused, LibraryNotFound, LibraryVersionError,
                     RunEnded, TooSoon, status_name)
from ._recorder import Recorder, RecorderState
from .session import Frame, ModuleState, Session, Stream, Value
from ._raw import Answer
from ._conversation import Conversation
from ._operation import (Operation, OperationCode, OperationState, OperationWarning, Recovery,
                         WriteHeldWarning)
from .consent import (ConsentLine, ConsentRecord, ConsentStore, confirm_lines,
                      consent_fill, consent_lines, consent_title,
                      default_path as consent_path)
from .recording import (Column, GuessedMap, Imported, Marker, RecordedConditionEvent,
                        RecordedConditions, RecordedFrame, Recording, Signal, Stats, Stretch,
                        guess_csv_map, import_candump, import_csv, read_frames)
from .export import (Estimate, EstimatedSize, Exported, LeftOut, estimate_csv, export_csv,
                     export_folder, export_pcapng)
from .health import HealthReport, health_report
from .lookup import (DtcTitle, VinInfo, decode_vin, dtc_format_uds, dtc_status_class,
                     dtc_status_state, dtc_title, dtc_title_uds, module_code_emissions_lists)
from .sim import Reply, Sim
from .signals import (Evaluation, ExprCheck, Gauge, Plan, Plugin, Publisher, PutVariant, SignalFile,
                      Source, expr_names)
from ._merge import Module, Note, Part
from .conditions import (Alert, Binding, Checks, Condition, ConditionEvent, ConditionSet,
                         ConditionState, Finding, Record, Resolved, Term)
from . import _ecuio as c

__all__ = [
    "__version__", "library_path", "core_version", "c",
    "Error", "CheckFailed", "ExprRefused", "LibraryNotFound", "LibraryVersionError",
    "status_name", "TooSoon", "WriteHeldWarning", "RunEnded", "OperationWarning",
    "Session", "Stream", "Frame", "Value", "Recorder", "RecorderState", "ModuleState",
    "Answer", "Recording", "Signal", "Marker", "Column", "Stats", "Stretch",
    "RecordedConditions", "RecordedConditionEvent",
    "import_csv", "import_candump", "Imported", "read_frames", "RecordedFrame",
    "guess_csv_map", "GuessedMap",
    "export_pcapng", "export_csv", "export_folder", "Exported", "LeftOut",
    "estimate_csv", "Estimate", "EstimatedSize", "health_report", "HealthReport",
    "decode_vin", "VinInfo", "dtc_title", "DtcTitle", "dtc_format_uds", "dtc_title_uds",
    "dtc_status_state", "dtc_status_class", "module_code_emissions_lists",
    "Sim", "Reply", "SignalFile", "Plugin", "Gauge", "Source", "PutVariant",
    "ExprCheck", "Evaluation", "Publisher", "expr_names", "Part", "Module", "Note",
    "ConsentStore", "ConsentRecord", "ConsentLine", "consent_lines", "confirm_lines",
    "consent_fill", "consent_title", "consent_path",
    "Conversation", "Plan", "Operation", "OperationCode", "OperationState", "Recovery",
    "ConditionSet", "Condition", "Term", "Alert", "Record", "Checks", "Binding", "Resolved",
    "ConditionEvent", "ConditionState", "Finding",
]
