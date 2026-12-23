<schema xmlns="http://purl.oclc.org/dml/schematron">
  <title>Dispatch policy</title>
  <ns prefix="d" uri="urn:dispatch"/>
  <phase id="audit"><active pattern="release"/></phase>
  <pattern id="release">
    <rule context="d:parcel">
      <assert test="@state = 'ready'" diagnostics="state">Parcel must be ready.</assert>
    </rule>
  </pattern>
  <diagnostics><diagnostic id="state">Review state.</diagnostic></diagnostics>
</schema>
